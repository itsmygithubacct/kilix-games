"""Exercise the local 4B picker and sandbox with an offline catalog double."""
from pathlib import Path
import subprocess
import tempfile
import unittest

LIB = Path(__file__).resolve().parents[1] / "libexec"
ASSET = "qwen3.5-4b-q4km"
NAME = "Qwen3.5-4B-Q4_K_M.gguf"
DIGEST = "555b4751e90246426c9b1d98fc5a86966c29cd566da1d770f72d003203366587"
SETUP = ("fetch", "gguf", "qwen3.5-4b-q4")


class Qwen(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="room catalog ")
        self.addCleanup(temp.cleanup)
        self.root = root = Path(temp.name)
        self.file = root / "assets" / ASSET / NAME
        self.log = root / "calls"
        self.build = root / ".local/gpu_terminal/kilix/sources/kilix-llm/build"
        self.env = dict(HOME=str(root), PATH=f"{root}:/usr/bin:/bin",
                        DIGEST=DIGEST, ASSET=ASSET, PUZZLLM_MODEL=str(self.file),
                        PUZZLLM_STATE=str(root / "state"))
        for name, body in {
            "omp": "exit 84",
            "curl": "touch \"$HOME/download\"; exit 82",
            "bwrap": "printf '%s\\n' \"$@\" >\"$HOME/args\"",
            "kilix": r'''
echo "$*" >>"$HOME/calls"
test "$#" = 3 && test "$1" = models && test "$3" = "$ASSET" || exit 81
case "$2" in
    show) printf '{"binding":{"asset_id":"%s","manifest_digest":"%s"},"root":"%s"}\n' \
              "$ASSET" "$DIGEST" "$HOME" ;;
    ensure) read -r answer || exit 2
            test "$answer" = fixture || exit 3 ;;
    verify) test -f "$HOME/receipt" || exit 4
            printf '{"verified":"%s","manifest_digest":"%s","root":"%s"}\n' \
                "$ASSET" "$DIGEST" "$HOME" ;;
    *) exit 80 ;;
esac
''',
        }.items():
            program = root / name
            program.write_text("#!/bin/sh\nset -eu\n" + body + "\n")
            program.chmod(0o700)

    def use(self, tool, *args, text="", rc=0):
        result = subprocess.run([LIB / ("puzzllm-" + tool), *args], input=text,
                                env=self.env, text=True, capture_output=True, timeout=15)
        self.assertEqual(result.returncode, rc, result.stderr)
        self.assertFalse((self.root / "download").exists())
        return result.stdout.strip()

    def installed(self):
        self.file.parent.mkdir(parents=True)
        with self.file.open("wb") as out:
            out.truncate(2_740_937_888)  # sparse fixture
        (self.root / "receipt").touch()

    @staticmethod
    def server(directory):
        program = directory / "bin/llama-server"
        program.parent.mkdir(parents=True)
        program.write_text("#!/bin/sh\nexit 85\n")
        program.chmod(0o700)
        return program

    def check_server(self, expected):
        paths = dict(line.split("=", 1) for line in self.use("sandbox", "paths").splitlines())
        self.assertEqual(paths["llama_server"], str(expected))

    def test_runtime_selection(self):
        cpu = self.server(self.build / "llama.cpp")
        gpu = self.server(self.build / "llama.cpp-vulkan")
        self.check_server(cpu)
        self.env["PUZZLLM_GPU"] = "Vulkan1"
        self.check_server(gpu)
        self.env["PUZZLLM_COMPUTE"] = "cpu"
        self.check_server(cpu)
        self.env["PUZZLLM_COMPUTE"] = "gpu"
        self.env.pop("PUZZLLM_GPU")
        self.check_server(gpu)
        self.assertFalse(self.log.exists())

    def test_custom_install_and_precedence(self):
        source = self.root / "custom sources"
        self.env["KILIX_LLM_SOURCES"] = str(source)
        vulkan = self.server(source / "kilix-llm/build/llama.cpp-vulkan")
        self.check_server(vulkan)
        build = self.root / "other build"
        self.env["KILIX_LLM_BUILD_DIR"] = str(build)
        self.check_server(self.server(build))
        self.env["PUZZLLM_LLAMA_SERVER"] = str(vulkan)
        self.check_server(vulkan)
        self.assertFalse(self.log.exists())

    def test_decline_and_closed_input(self):
        self.use(*SETUP, text="no\n", rc=3)
        self.use(*SETUP, rc=2)
        self.assertFalse(self.file.exists())
        self.assertFalse((self.root / "receipt").exists())
        self.assertEqual(self.log.read_text().splitlines(),
                         [f"models show {ASSET}", f"models ensure {ASSET}"] * 2)

    def test_passthrough_and_revision(self):
        self.use(*SETUP, text="fixture\n")
        self.env["DIGEST"] = "0" * 64
        self.use(*SETUP, text="fixture\n", rc=2)
        self.assertEqual(self.log.read_text().count("models ensure"), 1)

    def test_picker_only_reads_metadata(self):
        self.use("qwen", "path", rc=2)
        self.installed()
        self.assertEqual(self.use("qwen", "path"), str(self.file))
        self.file.write_bytes(b"partial")
        self.use("qwen", "path", rc=2)
        self.assertEqual(self.log.read_text().splitlines(), [f"models show {ASSET}"] * 3)

    def test_agent_requires_current_receipt_and_exact_file(self):
        self.installed()
        self.use("qwen", "verify", self.file)
        self.use("qwen", "verify", self.root / NAME, rc=2)
        self.env["DIGEST"] = "stale"
        self.use("sandbox", "agent", rc=2)
        self.env["DIGEST"] = DIGEST
        (self.root / "receipt").unlink()
        self.use("sandbox", "agent", rc=2)
        self.assertFalse((self.root / "args").exists())
        self.assertEqual(self.log.read_text().splitlines(), [f"models verify {ASSET}"] * 4)

    def test_room_uses_shared_model_and_full_context(self):
        self.installed()
        server = self.server(self.build / "llama.cpp")
        self.use("sandbox", "agent")
        args = (self.root / "args").read_text().splitlines()
        self.assertEqual(args[args.index("PUZZLLM_CTX") + 1], "32768")
        self.assertEqual(args[args.index("PUZZLLM_MODEL_ID") + 1], "qwen3.5-4b-q4_k_m")
        self.assertEqual(args[args.index("PUZZLLM_CATALOG_QWEN") + 1], "1")
        index = args.index("/opt/puzzllm/model.gguf")
        self.assertEqual(args[index-2:index], ["--ro-bind", str(self.file)])
        index = args.index("/opt/puzzllm/llama")
        self.assertEqual(args[index-2:index], ["--ro-bind", str(server.parent)])
        self.assertEqual(self.log.read_text().strip(), f"models verify {ASSET}")


if __name__ == "__main__":
    unittest.main()
