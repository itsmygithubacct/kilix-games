import base64
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import Mock, mock_open, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "libexec"))
import puzzllm_kilix_bridge as bridge


class PrivateDisplayTest(unittest.TestCase):
    def test_restricted_coding_tools_can_observe_and_focus_a_specific_pane(self):
        with patch.object(bridge.subprocess, "run", return_value=subprocess.CompletedProcess([], 0, b"shell text")) as run:
            read = ["get-text", "--match", "id:2", "--extent=screen"]
            self.assertEqual(bridge.restricted_control("kitten", read), (0, b"shell text"))
            self.assertEqual(run.call_args.args[0], ["kitten", "@", "--to", bridge.listen, *read])
            self.assertEqual(bridge.restricted_control("kitten", ["focus-window", "--match", "id:1"])[0], 0)
            run.reset_mock()
            for argv in (["launch", "/bin/sh"], ["get-text", "--match", "all"], ["ls", "--all-env-vars"]):
                self.assertEqual(bridge.restricted_control("kitten", argv)[0], 2)
            run.assert_not_called()

    def test_private_windows_start_without_terminal_bars(self):
        with patch.dict(bridge.os.environ), patch("builtins.open", mock_open()), \
             patch.object(bridge.subprocess, "Popen", side_effect=RuntimeError("captured")) as launch:
            with self.assertRaisesRegex(RuntimeError, "captured"):
                bridge.main("kitty", "kitten", 1)
        args = launch.call_args.args[0]
        configs = [args[i + 1] for i, arg in enumerate(args) if arg == "--config"]
        self.assertEqual(configs[-1], "/opt/puzzllm/bin/puzzllm-kilix.conf")
        private = (Path(bridge.__file__).parent / Path(configs[-1]).name).read_text().splitlines()
        for setting in ("tab_bar_style hidden", "window_title_bar_min_windows 0", "hide_window_decorations yes"):
            self.assertIn(setting, private)

    def test_input_and_close_select_only_the_exact_pane_role(self):
        environments = {role: {"PUZZLLM_PANE": role, "PUZZLLM_PANE_INIT": "/opt/puzzllm/bin/puzzllm-agent-init"}
                        for role in ("agent", "shell")}
        with patch.object(bridge, "window_id", return_value="101"), \
             patch.object(bridge.subprocess, "run", return_value=subprocess.CompletedProcess([], 0)) as run:
            for line, expected in (("type agent eA==", "agent"), ("type shell eA==", "shell"), ("close-agent", "agent")):
                bridge.handle(line, "kitten", {})
                cmd = run.call_args.args[0]
                selector = cmd[cmd.index("--match") + 1]
                self.assertTrue(selector.startswith("env:"))
                key, value = selector[4:].split("=", 1)
                matches = [role for role, env in environments.items()
                           if any(re.search(key, k) and re.search(value, v) for k, v in env.items())]
                self.assertEqual(matches, [expected])

    def test_capture_places_both_windows_before_reading_pixels(self):
        windows = {"agent": "", "shell": ""}
        sizes, placed = {}, {}
        with patch.object(bridge, "window_id", side_effect=windows.get), \
             patch.object(bridge.subprocess, "run", return_value=subprocess.CompletedProcess([], 0)) as run, \
             patch.object(bridge.os.path, "isfile", return_value=False):
            bridge.handle("resize agent 888 934", "kitten", sizes)
            bridge.handle("resize shell 888 534", "kitten", sizes)
            bridge.capture(sizes, placed)
            run.assert_not_called()
            windows.update(agent="101", shell="102")
            bridge.capture(sizes, placed)
            commands = [c.args[0] for c in run.call_args_list]
            self.assertEqual(commands[:2], [
                ["xdotool", "windowmove", "101", "0", "0", "windowsize", "101", "888", "934"],
                ["xdotool", "windowmove", "102", "1024", "0", "windowsize", "102", "888", "534"],
            ])
            self.assertEqual([cmd[:3] for cmd in commands[2:]], [
                ["import", "-window", "101"], ["import", "-window", "102"],
            ])
            run.reset_mock()
            windows["agent"] = "103"
            bridge.handle("resize shell 720 400", "kitten", sizes)
            bridge.capture(sizes, placed)
            self.assertEqual(placed, {"agent": ("103", 888, 934), "shell": ("102", 720, 400)})
            self.assertEqual(run.call_args_list[0].args[0][1:5], ["windowmove", "103", "0", "0"])
            self.assertEqual(run.call_args_list[1].args[0][1:5], ["windowmove", "102", "1024", "0"])

    def test_goal_click_and_idle_delivery_target_only_the_coding_window(self):
        with TemporaryDirectory() as folder, patch.object(bridge, "root", folder), \
             patch.object(bridge, "agent_window", return_value=([], 9)), \
             patch.object(bridge, "ready_for_goal", side_effect=[False, True, True]), \
             patch.object(bridge.subprocess, "run") as run:
            request = Path(folder, "goals", "auto-request")
            request.parent.mkdir()
            request.write_text("11")
            bridge.handle("auto-goal 10", "kitten", {})
            bridge.handle("auto-goal 11", "kitten", {})
            run.assert_not_called()
            bridge.handle("auto-goal 11", "kitten", {})
            bridge.handle("auto-goal 11", "kitten", {})
            self.assertEqual(run.call_count, 2)
            self.assertEqual(Path(folder, "auto-receipt").read_text(), "11 sent\n")
            request.write_text("12")
            bridge.handle("auto-goal 12", "kitten", {})
            bridge.handle("goal agent", "kitten", {})
            self.assertEqual(run.call_count, 6)
            for typed, enter in zip(run.call_args_list[::2], run.call_args_list[1::2]):
                self.assertEqual(typed.kwargs["input"], b"complete the goal in GOAL.md")
                self.assertEqual(typed.args[0][4:], ["send-text", "--match", "id:9", "--stdin"])
                self.assertEqual(enter.args[0][4:], ["send-key", "--match", "id:9", "enter"])

    def test_native_idle_verdict_for_session_and_composer(self):
        try:
            from kilix_tui import pane_center
            import idleness
        except ImportError:
            self.skipTest("Kilix readiness modules are not installed in the test path")
        info = Mock()
        info.pane.id = 12
        with patch.object(pane_center.Inspector, "snapshot", return_value=Mock(panes=[info])), \
             patch.object(bridge.subprocess, "run") as capture:
            for provider, prompt in [("codex", "› "), ("claude", "────────────\n❯ \n────────────")]:
                for activity, screen, expected in [
                    ("working", prompt, False), ("waiting", prompt, False), ("idle", prompt, True),
                    ("idle", prompt.replace("› ", "› draft").replace("❯ ", "❯ draft"), False),
                    ("agent", prompt, False), ("idle", "", False),
                ]:
                    with self.subTest(provider=provider, activity=activity, screen=screen), \
                         patch.dict(bridge.os.environ, PUZZLLM_AGENT=provider):
                        info.to_dict.return_value = {"activity": activity, "coding_session": {"provider": provider}}
                        capture.return_value.stdout = screen
                        self.assertEqual(bridge.ready_for_goal("kitten", [], 12), expected)

    def test_kilix_harness_is_ready_only_at_an_empty_prompt(self):
        with patch.object(bridge.subprocess, "run") as capture, \
             patch.dict(bridge.os.environ, PUZZLLM_AGENT="kilix-harness"):
            for screen, expected in [("reply\nkilix \u276f \n\n", True), ("kilix \u276f draft\n", False),
                                     ("goal \u276f \n", False), ("working...\n", False), ("", False)]:
                with self.subTest(screen=screen):
                    capture.return_value.stdout = screen
                    self.assertEqual(bridge.ready_for_goal("kitten", [], 12), expected)
            self.assertNotIn("--ansi", capture.call_args.args[0])

    def test_uncertain_enter_is_never_replayed(self):
        with TemporaryDirectory() as folder, patch.object(bridge, "root", folder), \
             patch.object(bridge, "agent_window", return_value=([], 9)), \
             patch.object(bridge, "ready_for_goal", return_value=True), \
             patch.object(bridge.subprocess, "run", side_effect=[None, subprocess.TimeoutExpired("enter", 2)]) as run:
            request = Path(folder, "goals", "auto-request")
            request.parent.mkdir()
            request.write_text("1")
            bridge.handle("auto-goal 1", "kitten", {})
            bridge.handle("auto-goal 1", "kitten", {})
            self.assertEqual(run.call_count, 2)
            self.assertEqual(Path(folder, "auto-receipt").read_text(), "1 attempted\n")

    def test_submit_and_restart_share_the_private_kitten(self):
        with patch.object(bridge, "window_id", return_value="101"), \
             patch.object(bridge.subprocess, "run", return_value=subprocess.CompletedProcess([], 0)) as run:
            goal = b"Complete the goal in GOAL.md."
            encoded = base64.b64encode(goal + b"\n").decode()
            bridge.handle("type agent " + encoded, "/private/kitten", {})
            bridge.handle("restart-agent", "/private/kitten", {})
            self.assertEqual(run.call_args_list[0].kwargs["input"], goal + b"\r")
            self.assertEqual([c.args[0][:5] for c in run.call_args_list], [
                ["/private/kitten", "@", "--to", bridge.listen, operation]
                for operation in ("send-text", "close-window", "launch")
            ])


class Window:
    """What kilix_embed_pane.Engine.launch returns, for these tests."""
    def __init__(self, map_path, cols, rows, cw, ch):
        self.map, self.cols, self.rows, self.cell_width, self.cell_height = map_path, cols, rows, cw, ch
        self.token = "f" * 32


class EmbeddedPaneTest(unittest.TestCase):
    """The bridge with an engine that has embedded windows."""

    def setUp(self):
        self.tmp = TemporaryDirectory()
        self.root = self.tmp.name
        Path(self.root, "frames").mkdir()
        Path(self.root, "rt", "embed").mkdir(parents=True)
        self.count = 0

        def launch(argv, cols, rows, cell_size, env=(), cwd=None, title=None):
            self.count += 1
            path = Path(self.root, "rt", "embed", f"7-{self.count}-0123456789ab.kepm")
            path.write_bytes(b"KEPM")
            return Window(str(path), cols, rows, *cell_size)

        self.engine = Mock()
        self.engine.launch.side_effect = launch
        self.inputs = Mock()
        patches = [patch.object(bridge, "root", self.root), patch.object(bridge, "embed_mode", True),
                   patch.object(bridge, "engine", self.engine), patch.object(bridge, "inputs", self.inputs),
                   patch.object(bridge, "panes", {}), patch.object(bridge, "asked", set()),
                   patch.object(bridge, "launched", set()),
                   patch.object(bridge, "cells", {"agent": [100, 36, 9, 17], "shell": [70, 18, 9, 17]}),
                   patch.object(bridge.subprocess, "run", return_value=subprocess.CompletedProcess([], 0))]
        for p in patches:
            p.start()
            self.addCleanup(p.stop)
        self.run_calls = bridge.subprocess.run

    def tearDown(self):
        self.tmp.cleanup()

    def descriptor(self, role):
        path = Path(self.root, "frames", role + ".embed")
        return path.read_text() if path.exists() else None

    def start(self):
        bridge.handle("cells agent 80 30 9 18", "kitten", {})
        bridge.handle("cells shell 40 10 9 18", "kitten", {})
        bridge.embed_tick(bridge.time.time())

    def test_panes_launch_at_the_games_grid_and_are_named_for_it(self):
        self.start()
        calls = {c.args[0][-1]: c for c in self.engine.launch.call_args_list}
        agent = self.engine.launch.call_args_list[0]
        self.assertEqual(agent.args, (["/opt/puzzllm/bin/puzzllm-kilix", "--pane", "agent"], 80, 30, (9, 18)))
        self.assertEqual(agent.kwargs, {"env": ["PUZZLLM_PANE=agent"], "cwd": "/kilix", "title": "agent"})
        self.assertIn("/opt/puzzllm/bin/puzzllm-shell-init", calls)
        self.assertEqual(self.descriptor("agent"), "rt/embed/7-1-0123456789ab.kepm\n")
        self.assertEqual(self.descriptor("shell"), "rt/embed/7-2-0123456789ab.kepm\n")
        bridge.handle("cells agent 90 31 9 18", "kitten", {})
        self.engine.resize.assert_called_once_with(bridge.panes["agent"], 90, 31, (9, 18))
        self.assertEqual(self.engine.launch.call_count, 2)
        for call in self.run_calls.call_args_list:
            self.assertNotEqual(call.args[0][0], "xdotool")

    def test_pointer_wheel_and_keys_become_embed_input(self):
        self.start()
        agent = bridge.panes["agent"]
        sent = self.inputs.send
        bridge.handle("click agent 20,40,3,3", "kitten", {})
        self.assertEqual([c.args for c in sent.call_args_list],
                         [(agent, ["mouse", "0", "1", "2", "2", "2", "4"]),
                          (agent, ["mouse", "1", "1", "2", "2", "2", "4"])])
        sent.reset_mock()
        bridge.handle("click agent 9,0,1,1", "kitten", {})
        bridge.handle("click agent 10,0,0,1", "kitten", {})
        bridge.handle("click agent 11,0,2,2", "kitten", {})
        self.assertEqual([c.args[1] for c in sent.call_args_list],
                         [["mouse", "0", "0", "1", "0", "0", "0"], ["mouse", "2", "-1", "1", "0", "1", "0"],
                          ["mouse", "1", "2", "1", "0", "2", "0"]])
        sent.reset_mock()
        bridge.handle("scroll agent 3 20,40", "kitten", {})
        bridge.handle("scroll agent -40 0,0", "kitten", {})
        self.assertEqual([c.args[1] for c in sent.call_args_list],
                         [["scroll", "-3", "2", "2", "2", "4"], ["scroll", "12", "0", "0", "0", "0"]])
        sent.reset_mock()
        for chord, spec in (("Return", "enter"), ("ctrl+c", "ctrl+c"), ("ctrl+shift+Prior", "ctrl+shift+page_up"),
                            ("F5", "f5"), ("shift+Tab", "shift+tab")):
            bridge.handle("key agent " + chord, "kitten", {})
            self.assertEqual(sent.call_args.args, (agent, ["key", spec]))
        sent.reset_mock()
        bridge.handle("key agent meta+x", "kitten", {})
        sent.assert_not_called()
        bridge.handle("focus shell", "kitten", {})
        self.assertEqual(sorted((c.args[0] is agent, c.args[1][1]) for c in sent.call_args_list),
                         [(False, "in"), (True, "out")])

    def test_typing_prefers_one_send_text_and_falls_back_to_the_window(self):
        self.start()
        bridge.handle("type agent " + base64.b64encode(b"goal\n").decode(), "kitten", {})
        cmd = self.run_calls.call_args.args[0]
        self.assertIn("send-text", cmd)
        self.assertEqual(self.run_calls.call_args.kwargs["input"], b"goal\r")
        self.inputs.send_bytes.assert_not_called()
        self.run_calls.return_value = subprocess.CompletedProcess([], 1)
        bridge.handle("type agent " + base64.b64encode(b"goal\n").decode(), "kitten", {})
        self.inputs.send_bytes.assert_called_once_with(bridge.panes["agent"], b"goal\r")
        for call in self.run_calls.call_args_list:
            self.assertNotEqual(call.args[0][0], "xdotool")

    def test_a_map_outside_the_runtime_folder_is_never_named(self):
        bridge.publish("agent", Window(str(Path(self.root, "g", "x.kepm")), 2, 2, 1, 1))
        bridge.publish("shell", Window("/etc/passwd", 2, 2, 1, 1))
        bridge.publish("shell", Window(str(Path(self.root, "rt", "embed", "..", "7-1-0.kepm")), 2, 2, 1, 1))
        self.assertIsNone(self.descriptor("agent"))
        self.assertIsNone(self.descriptor("shell"))

    def test_a_gone_window_is_withdrawn_and_restart_launches_a_new_one(self):
        self.start()
        Path(bridge.panes["shell"].map).unlink()
        bridge.embed_tick(bridge.time.time())
        self.assertIsNone(self.descriptor("shell"))
        self.assertNotIn("shell", bridge.panes)
        bridge.embed_tick(bridge.time.time() - 10)
        self.assertEqual(self.engine.launch.call_count, 2, "an exited pane is not relaunched on its own")
        # The closing agent's map may outlive close-window for a moment.
        bridge.handle("restart-agent", "kitten", {})
        self.assertEqual(self.engine.launch.call_count, 3)
        self.assertEqual(self.descriptor("agent"), "rt/embed/7-3-0123456789ab.kepm\n")

    def test_panes_launch_with_defaults_when_the_game_is_silent(self):
        bridge.embed_tick(bridge.time.time())
        self.engine.launch.assert_not_called()
        bridge.embed_tick(bridge.time.time() - 3)
        self.assertEqual(sorted(c.args[1:4] for c in self.engine.launch.call_args_list),
                         [(70, 18, (9, 17)), (100, 36, (9, 17))])


if __name__ == "__main__":
    unittest.main()
