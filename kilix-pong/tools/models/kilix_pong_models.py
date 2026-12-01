#!/usr/bin/env python3
"""kilix-pong's model helper: Needle 2, Needle 3 or LFM2 as a pong player.

kilix-pong starts one of these per model side (``--backend needle2|needle3|
lfm2``) with stdin and stdout on a socket, and speaks one line each way:

    helper -> game   READY <backend>            once the model is loaded
                     FAIL <reason>              cannot load; then it exits
    game -> helper   ASK <seq> <state text>
    helper -> game   ANS <seq> <percent> <up|straight|down>
                     BAD <seq> <reason>         the model's answer was unusable

The model gets one tool, ``move_paddle(percent, aim)``, and the state text
as the user request. Its reply is parsed strictly: exactly one call to
move_paddle with an integer percent in 0..100 and one of the three aims, and
nothing else. Anything else is BAD. See docs/model-players.md.

The models are the ones kilix-needle installed (their licences were accepted
there); they are used in place and never copied. The root is
$KILIX_PONG_MODEL_ASSETS, default ~/.local/gpu_terminal/kilix/data/desktop-apps/assets.

    needle2   needle2-runtime/cactus_needle-*.whl (libneedle.so, base weights)
    needle3   needle3-kilix-commands/libneedle3-cached.so + weights.cact
    lfm2      lfm2-kilix-commands/model.gguf + runtime/llama-server (CPU)

``--probe`` instead reads ASK lines from stdin and prints JSON timings, for
tools/models/probe_models.py.
"""
from __future__ import annotations

import ast
import ctypes
import glob
import json
import os
import secrets
import signal
import shutil
import socket
import subprocess
import sys
import time
import urllib.error
import urllib.request
import zipfile

TOOL = {
    "name": "move_paddle",
    "description": "Move the pong paddle to where the ball arrives.",
    "parameters": {
        "type": "object",
        "properties": {
            "percent": {
                "type": "integer",
                "description": "How far down the edge the ball arrives, 0 to 100.",
            },
            "aim": {
                "type": "string",
                "description": "Return direction.",
                "enum": ["up", "straight", "down"],
            },
        },
        "required": ["percent", "aim"],
    },
}
AIMS = ("up", "straight", "down")


class Unusable(ValueError):
    """The model answered, but not with one well-formed move_paddle call."""


class LoadError(RuntimeError):
    """The model or its runtime is not there or would not start."""


def assets_root() -> str:
    root = os.environ.get("KILIX_PONG_MODEL_ASSETS")
    if root:
        return root
    return os.path.join(os.path.expanduser("~"), ".local", "gpu_terminal", "kilix", "data",
                        "desktop-apps", "assets")


def check_call(calls) -> tuple[int, str]:
    """The (percent, aim) of exactly one well-formed move_paddle call."""
    if not isinstance(calls, list) or len(calls) != 1:
        raise Unusable(f"{len(calls) if isinstance(calls, list) else 'no'} calls")
    call = calls[0]
    if not isinstance(call, dict) or call.get("name") != "move_paddle":
        raise Unusable("not a move_paddle call")
    args = call.get("arguments")
    if not isinstance(args, dict) or set(args) != {"percent", "aim"}:
        raise Unusable("wrong arguments")
    percent, aim = args["percent"], args["aim"]
    if type(percent) is not int or not 0 <= percent <= 100:
        raise Unusable("percent out of range")
    if aim not in AIMS:
        raise Unusable("bad aim")
    return percent, aim


def _die_with_parent(sig: int) -> None:
    libc = ctypes.CDLL(None, use_errno=True)
    libc.prctl(1, sig, 0, 0, 0)          # PR_SET_PDEATHSIG


# ---------- Needle 2: libneedle.so from the cactus_needle wheel ----------

class Needle2:
    name = "needle2"

    def __init__(self) -> None:
        wheels = sorted(glob.glob(os.path.join(assets_root(), "needle2-runtime",
                                               "cactus_needle-*.whl")))
        if not wheels:
            raise LoadError("needle2 runtime not installed")
        try:
            with zipfile.ZipFile(wheels[-1]) as wheel:
                data = wheel.read("needle/libneedle.so")
        except (OSError, KeyError, zipfile.BadZipFile) as error:
            raise LoadError(f"needle2 wheel unreadable: {error}") from error
        # Loaded from memory: nothing is unpacked to disk.
        self.fd = os.memfd_create("libneedle.so")
        os.write(self.fd, data)
        try:
            lib = ctypes.CDLL(f"/proc/self/fd/{self.fd}")
        except OSError as error:
            raise LoadError(f"needle2 library will not load: {error}") from error
        lib.needle_init.argtypes = [ctypes.c_char_p] * 3
        lib.needle_init.restype = ctypes.c_int
        lib.needle_complete.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.c_char_p,
                                        ctypes.c_int]
        lib.needle_complete.restype = ctypes.c_int
        lib.needle_reset.argtypes = []
        if lib.needle_init(None, json.dumps([TOOL]).encode(), None) <= 0:
            raise LoadError("needle_init failed")
        self.lib = lib
        self.buffer = ctypes.create_string_buffer(64 * 1024)

    def decide(self, text: str) -> tuple[int, str]:
        self.lib.needle_reset()
        written = self.lib.needle_complete(text.encode(), 256, self.buffer, len(self.buffer))
        if written < 0:
            raise Unusable(f"needle_complete {written}")
        try:
            reply = json.loads(self.buffer.value.decode("utf-8"))
        except (UnicodeError, ValueError) as error:
            raise Unusable("reply is not JSON") from error
        if not isinstance(reply, dict) or reply.get("success") is not True:
            raise Unusable(str(reply.get("error_code") if isinstance(reply, dict) else "")
                           or "no success")
        return check_call(reply.get("function_calls"))


# ---------- Needle 3: the cached CPU library (kilix-commands tune) ----------

def _x86_64_v3() -> bool:
    try:
        with open("/proc/cpuinfo", encoding="ascii", errors="replace") as info:
            flags = next((line.split(":", 1)[1].split() for line in info
                          if line.startswith("flags")), [])
    except OSError:
        return False
    return {"avx", "avx2", "fma", "bmi1", "bmi2", "f16c", "movbe"} <= set(flags)


class Needle3:
    name = "needle3"

    def __init__(self) -> None:
        base = os.path.join(assets_root(), "needle3-kilix-commands")
        library = os.path.join(base, "libneedle3-cached.so")
        weights = os.path.join(base, "weights.cact")
        if not (os.path.isfile(library) and os.path.isfile(weights)):
            raise LoadError("needle3 not installed")
        if not _x86_64_v3():
            raise LoadError("needle3 needs an x86-64-v3 CPU")
        c = ctypes
        try:
            lib = c.CDLL(library)
        except OSError as error:
            raise LoadError(f"needle3 library will not load: {error}") from error
        lib.needle_v3_cached_load.argtypes = [c.c_char_p, c.c_char_p]
        lib.needle_v3_cached_load.restype = c.c_void_p
        lib.needle_v3_cached_complete.argtypes = [
            c.c_void_p, c.c_char_p, c.c_size_t, c.c_bool, c.c_bool,
            c.POINTER(c.c_uint32), c.POINTER(c.c_size_t)]
        lib.needle_v3_cached_complete.restype = c.c_void_p
        lib.needle_free_str.argtypes = [c.c_void_p]
        lib.needle_free_str.restype = None
        lib.needle_last_error.argtypes = []
        lib.needle_last_error.restype = c.c_char_p
        tools = json.dumps([TOOL], separators=(",", ":")).encode()
        self.handle = lib.needle_v3_cached_load(weights.encode(), tools)
        if not self.handle:
            raise LoadError((lib.needle_last_error() or b"needle3 load failed")
                            .decode(errors="replace"))
        self.lib = lib

    def decide(self, text: str) -> tuple[int, str]:
        c = ctypes
        stop, positions = c.c_uint32(99), c.c_size_t()
        pointer = self.lib.needle_v3_cached_complete(self.handle, text.encode(), 64, True, True,
                                                     c.byref(stop), c.byref(positions))
        if not pointer:
            raise Unusable("completion failed")
        try:
            reply = c.string_at(pointer).decode("utf-8", errors="replace")
        finally:
            self.lib.needle_free_str(pointer)
        if stop.value not in (0, 1):
            raise Unusable("ran out of tokens")
        if reply.count("<tool_call>") != 1 or reply.count("</tool_call>") != 1:
            raise Unusable("no single tool call")
        payload, after = reply.split("<tool_call>", 1)[1].split("</tool_call>", 1)
        if after.strip():
            raise Unusable("text after the tool call")
        try:
            calls = json.loads(payload)
        except ValueError as error:
            raise Unusable("tool call is not JSON") from error
        return check_call(calls)


# ---------- LFM2: its llama-server on loopback, CPU only ----------

SYSTEM = "Use the available tools for the user request."


class Lfm2:
    name = "lfm2"

    def __init__(self) -> None:
        base = os.path.join(assets_root(), "lfm2-kilix-commands")
        model = os.path.join(base, "model.gguf")
        runtime = os.path.join(base, "runtime")
        server = os.path.join(runtime, "llama-server")
        if not (os.path.isfile(model) and os.access(server, os.X_OK)):
            raise LoadError("lfm2 not installed")
        self.start(model, server, runtime)

    def start(self, model: str, server: str, runtime: str) -> None:
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            port = probe.getsockname()[1]
        self.key = secrets.token_hex(16)
        self.url = f"http://127.0.0.1:{port}"
        self.opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
        env = dict(os.environ, CUDA_VISIBLE_DEVICES="", HIP_VISIBLE_DEVICES="",
                   LD_LIBRARY_PATH=runtime)
        argv = [server, "-m", model, "--device", "none", "--gpu-layers", "0",
                "--ctx-size", "2048", "--parallel", "1", "--jinja", "--reasoning", "off",
                "--host", "127.0.0.1", "--port", str(port), "--no-webui",
                "--api-key", self.key]
        try:
            self.process = subprocess.Popen(
                argv, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL, env=env,
                preexec_fn=lambda: _die_with_parent(signal.SIGKILL))
        except OSError as error:
            raise LoadError(f"lfm2 server will not start: {error.strerror}") from error
        deadline = time.monotonic() + 90
        while time.monotonic() < deadline:
            if self.process.poll() is not None:
                raise LoadError(f"{self.name} server exited during startup")
            try:
                request = urllib.request.Request(self.url + "/health",
                                                 headers={"Authorization": "Bearer " + self.key})
                with self.opener.open(request, timeout=1) as response:
                    if response.status == 200:
                        return
            except (OSError, urllib.error.URLError):
                time.sleep(0.1)
        self.close()
        raise LoadError(f"{self.name} server did not start in time")

    def post(self, path: str, payload: dict) -> dict:
        if self.process.poll() is not None:
            raise LoadError(f"{self.name} server exited")
        request = urllib.request.Request(
            self.url + path, data=json.dumps(payload).encode(),
            headers={"Content-Type": "application/json", "Authorization": "Bearer " + self.key})
        with self.opener.open(request, timeout=30) as response:
            value = json.loads(response.read(1024 * 1024))
        if not isinstance(value, dict):
            raise Unusable("server answer is not an object")
        return value

    def decide(self, text: str) -> tuple[int, str]:
        rendered = self.post("/apply-template", {
            "messages": [{"role": "system", "content": SYSTEM},
                         {"role": "user", "content": text}],
            "tools": [{"type": "function", "function": TOOL}],
            "add_generation_prompt": True})
        prompt = rendered.get("prompt")
        if not isinstance(prompt, str):
            raise Unusable("no prompt from the template")
        reply = self.post("/completion", {"prompt": prompt, "temperature": 0, "seed": 17,
                                          "n_predict": 48, "cache_prompt": True})
        content = reply.get("content")
        if not isinstance(content, str):
            raise Unusable("no content")
        # The tool-call markers are special tokens the server leaves out of
        # the text; strip them if they are there.
        body = content.strip().removeprefix("<|tool_call_start|>")
        body = body.removesuffix("<|im_end|>").strip().removesuffix("<|tool_call_end|>").strip()
        try:
            node = ast.parse(body, mode="eval").body
        except (SyntaxError, ValueError, RecursionError) as error:
            raise Unusable("not a call list") from error
        if not isinstance(node, ast.List):
            raise Unusable("not a call list")
        calls = []
        for item in node.elts:
            if not isinstance(item, ast.Call) or not isinstance(item.func, ast.Name) or item.args:
                raise Unusable("not a keyword call")
            args = {}
            for keyword in item.keywords:
                if keyword.arg is None or keyword.arg in args:
                    raise Unusable("bad keyword")
                try:
                    args[keyword.arg] = ast.literal_eval(keyword.value)
                except (ValueError, TypeError, SyntaxError) as error:
                    raise Unusable("argument is not a literal") from error
            calls.append({"name": item.func.id, "arguments": args})
        return check_call(calls)

    def close(self) -> None:
        if self.process.poll() is None:
            self.process.terminate()
            try:
                self.process.wait(timeout=3)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait()


# ---------- Qwen 3.5 0.8B: a stock GGUF on llama.cpp's llama-server ----------

QWEN_OLLAMA_NAME = "qwen3.5:0.8b"


def qwen_gguf() -> str:
    """KILIX_PONG_QWEN_GGUF, else the GGUF behind Ollama's qwen3.5:0.8b."""
    path = os.environ.get("KILIX_PONG_QWEN_GGUF", "")
    if path:
        return path
    try:
        modelfile = subprocess.run(["ollama", "show", QWEN_OLLAMA_NAME, "--modelfile"], capture_output=True,
                                   text=True, timeout=10, check=False).stdout
    except (OSError, subprocess.TimeoutExpired):
        return ""
    for line in modelfile.splitlines():
        if line.startswith("FROM ") and line[5:].strip().startswith("/"):
            return line[5:].strip()
    return ""


def qwen_server() -> tuple[str, str]:
    """A llama-server and its library folder: LFM2's bundled build (CPU), else
    Ollama's, else one on PATH."""
    bundled = os.path.join(assets_root(), "lfm2-kilix-commands", "runtime")
    for folder in (bundled, "/usr/local/lib/ollama"):
        server = os.path.join(folder, "llama-server")
        if os.access(server, os.X_OK):
            return server, folder
    found = shutil.which("llama-server")
    return (found, os.path.dirname(found)) if found else ("", "")


class Qwen(Lfm2):
    """Qwen 3.5 0.8B through llama.cpp, thinking off, with the tool given in
    the chat template; llama-server parses its tool call."""
    name = "qwen"

    def __init__(self) -> None:
        model = qwen_gguf()
        server, runtime = qwen_server()
        if not (model and os.access(model, os.R_OK) and server):
            raise LoadError("qwen not installed")
        self.start(model, server, runtime)

    def decide(self, text: str) -> tuple[int, str]:
        reply = self.post("/v1/chat/completions", {
            "messages": [{"role": "system", "content": SYSTEM},
                         {"role": "user", "content": text}],
            "tools": [{"type": "function", "function": TOOL}], "tool_choice": "required",
            "temperature": 0, "seed": 17, "max_tokens": 64,
            "chat_template_kwargs": {"enable_thinking": False}})
        try:
            calls = reply["choices"][0]["message"].get("tool_calls") or []
            parsed = [{"name": c["function"]["name"], "arguments": json.loads(c["function"]["arguments"])}
                      for c in calls]
        except (KeyError, IndexError, TypeError, ValueError, AttributeError) as error:
            raise Unusable("no tool call") from error
        return check_call(parsed)


BACKENDS = {"needle2": Needle2, "needle3": Needle3, "lfm2": Lfm2, "qwen": Qwen}


def clean(text: str) -> str:
    return "".join(ch if " " <= ch <= "~" else "?" for ch in text)[:120]


def main(argv: list[str]) -> int:
    if len(argv) < 3 or argv[1] != "--backend" or argv[2] not in BACKENDS:
        print("usage: kilix_pong_models.py --backend needle2|needle3|lfm2|qwen [--probe]",
              file=sys.stderr)
        return 2
    probe = "--probe" in argv[3:]
    _die_with_parent(signal.SIGTERM)
    out = sys.stdout

    def say(line: str) -> None:
        out.write(line + "\n")
        out.flush()

    started = time.monotonic()
    try:
        model = BACKENDS[argv[2]]()
    except LoadError as error:
        say("FAIL " + clean(str(error)))
        return 1
    except Exception as error:     # noqa: BLE001 - any load failure is a FAIL line
        say("FAIL " + clean(f"{argv[2]} failed to load: {error}"))
        return 1
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    say(f"READY {argv[2]}" + (f" {time.monotonic() - started:.3f}" if probe else ""))
    try:
        for line in sys.stdin:
            parts = line.rstrip("\n").split(" ", 2)
            if len(parts) != 3 or parts[0] != "ASK" or not parts[1].isdigit():
                continue
            seq, text = parts[1], parts[2]
            began = time.monotonic()
            try:
                percent, aim = model.decide(text)
                answer = f"ANS {seq} {percent} {aim}"
            except Unusable as error:
                answer = f"BAD {seq} " + clean(str(error))
            except (OSError, urllib.error.URLError, LoadError) as error:
                say(f"BAD {seq} " + clean(f"runtime error: {error}"))
                return 1
            if probe:
                answer += f" {time.monotonic() - began:.3f}"
            say(answer)
    finally:
        if isinstance(model, Lfm2):
            model.close()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
