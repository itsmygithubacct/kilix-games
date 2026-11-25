#!/usr/bin/env python3
"""The draft-and-judge harness names: the picks the menu walks, and the command they start."""
import importlib.machinery
import importlib.util
import os
import pathlib
import stat
import subprocess
import sys
import tempfile
import unittest

HELPER = pathlib.Path(__file__).resolve().parents[1] / "libexec" / "puzzllm-ollama"
loader = importlib.machinery.SourceFileLoader("puzzllm_ollama_harness", str(HELPER))
spec = importlib.util.spec_from_loader(loader.name, loader)
helper = importlib.util.module_from_spec(spec)
loader.exec_module(helper)

FOUND = {"workers": ["qwen3.5-0.8b", "qwen3.5-4b", "claude"], "judges": ["d3-2b", "qwen3.5-4b", "claude"]}
FULL = "draft_judge_harness/W:qwen3.5-0.8b:4/W:claude:1/D:10/J:d3-2b"


class HarnessTests(unittest.TestCase):
    def test_the_picks_go_worker_slots_drafts_judge(self):
        name = "draft_judge_harness"
        self.assertEqual(helper.harness_options(name, FOUND), [f"{name}/W:{m}" for m in FOUND["workers"]])
        name += "/W:qwen3.5-0.8b"
        self.assertEqual(helper.harness_options(name, FOUND), [f"{name}:{n}" for n in range(1, 9)])
        name += ":4"
        self.assertEqual(helper.harness_options(name, FOUND),
                         [f"{name}/D:{n}" for n in (4, 8, 12, 16)] + [f"{name}/W:qwen3.5-4b", f"{name}/W:claude"])
        name += "/W:claude:1/D:10"
        self.assertEqual(helper.harness_options(name, FOUND), [f"{name}/J:{m}" for m in FOUND["judges"]])
        self.assertEqual(helper.harness_options(FULL, FOUND), [])

    def test_the_installed_pair_is_one_ready_row(self):
        self.assertEqual(helper.ready_pairs(FOUND),
                         [helper.READY_PAIR, helper.PAIR_2B, helper.PAIR_4B])
        self.assertEqual(helper.ready_pairs({"workers": ["qwen3.5-4b"], "judges": ["d3-2b"]}),
                         [helper.PAIR_2B])
        self.assertEqual(helper.ready_pairs({"workers": ["qwen3.5-4b"], "judges": ["qwen3.5-4b"]}),
                         [helper.PAIR_2B, helper.PAIR_4B])
        workers, drafts, judge = helper.parse_harness(helper.READY_PAIR)
        self.assertEqual((workers, drafts, judge), ([("qwen3.5-0.8b", 4)], 4, "d3-2b"))
        workers, drafts, judge = helper.parse_harness(helper.PAIR_2B)
        self.assertEqual((workers, drafts, judge), ([("qwen3.5-2b", 3)], 4, "d3-2b"))
        workers, drafts, judge = helper.parse_harness(helper.PAIR_4B)
        self.assertEqual((workers, drafts, judge), ([("qwen3.5-4b", 1)], 4, "qwen3.5-4b"))

    def test_the_harness_is_a_llama_cpp_row(self):
        ready = helper.READY_PAIR
        self.assertEqual(helper.llama_rows(None), [])
        self.assertEqual(helper.llama_rows(FOUND),
                         ["draft_judge_harness", ready, helper.PAIR_2B, helper.PAIR_4B])
        self.assertEqual(helper.llama_rows({"workers": ["qwen3.5-4b"], "judges": ["d3-2b"]}),
                         ["draft_judge_harness", helper.PAIR_2B])
        with tempfile.TemporaryDirectory() as state:
            launcher = os.path.join(state, "kilix-llm")
            with open(launcher, "w") as handle:
                handle.write('#!/bin/sh\n'
                             'if [ "$1" = stack ] && [ "$2" = choices ]; then\n'
                             '  printf \'%s\\n\' \'{"workers":["qwen3.5-0.8b"],"judges":["d3-2b"]}\'\n'
                             '  exit 0\n'
                             'fi\n'
                             'exit 1\n')
            os.chmod(launcher, os.stat(launcher).st_mode | stat.S_IXUSR)
            listed = subprocess.run([sys.executable, str(HELPER), "list-harness"],
                                    env=dict(os.environ, PUZZLLM_KILIX_LLM=launcher),
                                    capture_output=True, text=True, timeout=30)
            self.assertEqual(listed.returncode, 0, listed.stderr)
            self.assertEqual(listed.stdout.splitlines(),
                             ["0draft_judge_harness", "0" + ready, "0" + helper.PAIR_2B])

    def test_bad_names_are_refused(self):
        for name in ("draft_judge_harness/D:4", "draft_judge_harness/W:a:9", "draft_judge_harness/W:a:1/J:x",
                     "draft_judge_harness/W:a/W:b:1", "draft_judge_harness/W:a:1/W:a:2/D:2/J:x",
                     "draft_judge_harness/W:a:1/D:0/J:x", "other/W:a:1"):
            with self.assertRaises(ValueError, msg=name):
                helper.parse_harness(name)

    def test_a_finished_name_starts_the_stack_and_the_agent_gets_its_socket(self):
        with tempfile.TemporaryDirectory() as state:
            launcher = os.path.join(state, "kilix-llm")
            with open(launcher, "w") as handle:  # records its arguments, then makes the socket
                handle.write('#!/bin/sh\n'
                             'if [ "$1" = devices ]; then\n'
                             '  printf "%s\\n" "Vulkan0: Intel(R) UHD Graphics" "Vulkan1: Quadro RTX 3000"\n'
                             '  exit 0\nfi\n'
                             'printf "%s\\n" "$@" > "$(dirname "$0")/argv"\n'
                             'while [ "$1" != --socket ]; do shift; done\n: > "$2"\nexec sleep 30\n')
            os.chmod(launcher, os.stat(launcher).st_mode | stat.S_IXUSR)
            env = dict(os.environ, PUZZLLM_KILIX_LLM=launcher, PUZZLLM_CTX="16384")
            env.pop("PUZZLLM_GPU", None)
            env.pop("PUZZLLM_COMPUTE", None)
            done = subprocess.run([sys.executable, str(HELPER), "host", state, FULL, "sh", "-c",
                                   'test -e "$0" && echo ok', "@OLLAMA_SOCKET@"],
                                  env=env, capture_output=True, text=True, timeout=60)
            self.assertEqual((done.returncode, done.stdout), (0, "ok\n"), done.stderr)
            argv = pathlib.Path(state, "argv").read_text().split("\n")
            self.assertEqual(argv[:2], ["stack", "serve"])
            for flag, value in (("--ctx", "16384"), ("--drafts", "10"), ("--judge", "d3-2b"),
                                 ("--name", FULL), ("--device", "Vulkan1")):
                self.assertEqual(argv[argv.index(flag) + 1], value)
            self.assertEqual([argv[i + 1] for i, a in enumerate(argv) if a == "--worker"],
                             ["qwen3.5-0.8b:4", "claude:1"])

    def test_an_unfinished_name_does_not_start(self):
        with self.assertRaises(ValueError):
            helper.harness_argv("draft_judge_harness/W:a:1/D:2", "sock", "journal")

    def test_the_2b_row_downloads_before_the_stack_starts(self):
        with tempfile.TemporaryDirectory() as state:
            launcher = os.path.join(state, "kilix-llm")
            with open(launcher, "w") as handle:
                handle.write('#!/bin/sh\n'
                             'if [ "$1" = pull ]; then\n'
                             '  printf "%s\\n" "$@" >> "$(dirname "$0")/pull"\n'
                             '  exit 0\n'
                             'fi\n'
                             'if [ "$1" = stack ] && [ "$2" = choices ]; then\n'
                             '  printf \'%s\\n\' \'{"workers":["qwen3.5-0.8b"],"judges":["d3-2b"]}\'\n'
                             '  exit 0\n'
                             'fi\n'
                             'if [ "$1" = devices ]; then\n'
                             '  printf "%s\\n" "Vulkan1: Quadro RTX 3000"\n'
                             '  exit 0\n'
                             'fi\n'
                             'printf "%s\\n" "$@" > "$(dirname "$0")/argv"\n'
                             'while [ "$1" != --socket ]; do shift; done\n: > "$2"\nexec sleep 30\n')
            os.chmod(launcher, os.stat(launcher).st_mode | stat.S_IXUSR)
            env = dict(os.environ, PUZZLLM_KILIX_LLM=launcher)
            env.pop("PUZZLLM_GPU", None)
            env.pop("PUZZLLM_COMPUTE", None)
            done = subprocess.run([sys.executable, str(HELPER), "host", state, helper.PAIR_2B, "sh", "-c",
                                   'test -e "$0" && echo ok', "@OLLAMA_SOCKET@"],
                                  env=env, capture_output=True, text=True, timeout=60)
            self.assertEqual((done.returncode, done.stdout), (0, "ok\n"), done.stderr)
            self.assertIn("downloading qwen3.5-2b", done.stderr)
            self.assertNotIn("downloading d3-2b", done.stderr)
            self.assertEqual(pathlib.Path(state, "pull").read_text().splitlines(),
                             ["pull", "--model-id", "qwen3.5-2b"])
            argv = pathlib.Path(state, "argv").read_text().split("\n")
            self.assertEqual(argv[argv.index("--worker") + 1], "qwen3.5-2b:3")
            self.assertEqual(argv[argv.index("--judge") + 1], "d3-2b")

    def test_the_4b_judge_is_started_on_the_cpu(self):
        with tempfile.TemporaryDirectory() as state:
            launcher = os.path.join(state, "kilix-llm")
            fake_server = os.path.join(state, "llama-server")
            with open(launcher, "w") as handle:
                handle.write('#!/bin/sh\n'
                             'if [ "$1" = devices ]; then\n'
                             '  printf "%s\\n" "Vulkan0: Intel(R) UHD Graphics" "Vulkan1: Quadro RTX 3000"\n'
                             '  exit 0\nfi\n'
                             'printf "%s\\n" "$@" > "$(dirname "$0")/argv"\n'
                             'while [ "$1" != --socket ]; do shift; done\n: > "$2"\nexec sleep 30\n')
            with open(fake_server, "w") as handle:
                handle.write("#!/bin/sh\nexit 0\n")
            os.chmod(launcher, os.stat(launcher).st_mode | stat.S_IXUSR)
            os.chmod(fake_server, os.stat(fake_server).st_mode | stat.S_IXUSR)
            env = dict(os.environ, PUZZLLM_KILIX_LLM=launcher, PUZZLLM_STACK_LLAMA_SERVER=fake_server)
            env.pop("PUZZLLM_GPU", None)
            env.pop("PUZZLLM_COMPUTE", None)
            done = subprocess.run([sys.executable, str(HELPER), "host", state, helper.PAIR_4B, "sh", "-c",
                                   'test -e "$0" && echo ok', "@OLLAMA_SOCKET@"],
                                  env=env, capture_output=True, text=True, timeout=60)
            self.assertEqual((done.returncode, done.stdout), (0, "ok\n"), done.stderr)
            argv = pathlib.Path(state, "argv").read_text().split("\n")
            self.assertEqual(argv[argv.index("--worker") + 1], "qwen3.5-4b:1")
            self.assertEqual(argv[argv.index("--judge") + 1], "qwen3.5-4b")
            self.assertEqual(argv[argv.index("--judge-server") + 1],
                             str(pathlib.Path(HELPER).parent / "puzzllm-cpu-llama"))
            self.assertNotIn("--backend", argv)

    def test_the_cpu_judge_drops_gpu_offload(self):
        wrapper = pathlib.Path(HELPER).parent / "puzzllm-cpu-llama"
        with tempfile.TemporaryDirectory() as state:
            fake = os.path.join(state, "llama-server")
            with open(fake, "w") as handle:
                handle.write('#!/bin/sh\nprintf "%s\\n" "$@" > "$(dirname "$0")/got"\n')
            os.chmod(fake, os.stat(fake).st_mode | stat.S_IXUSR)
            done = subprocess.run([sys.executable, str(wrapper), "-m", "model.gguf", "-c", "4096",
                                   "-ngl", "99", "--device", "Vulkan1", "--host", "sock"],
                                  env=dict(os.environ, PUZZLLM_STACK_LLAMA_SERVER=fake),
                                  capture_output=True, text=True, timeout=30)
            self.assertEqual(done.returncode, 0, done.stderr)
            got = pathlib.Path(state, "got").read_text().splitlines()
            self.assertEqual(got, ["-m", "model.gguf", "-c", "4096", "--host", "sock", "-ngl", "0", "--device", "none"])


if __name__ == "__main__":
    unittest.main()
