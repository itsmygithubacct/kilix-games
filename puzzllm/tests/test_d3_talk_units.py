"""d3-talk-units is listed when d3:2b is installed and Pi is served by kilix-chat."""
import http.server
import json
import os
import runpy
import subprocess
import sys
import tempfile
import threading
import unittest
from pathlib import Path


class Tags(http.server.BaseHTTPRequestHandler):
    installed = ["d3:2b"]

    def log_message(self, *_):
        pass

    def do_GET(self):
        body = json.dumps({"models": [{"name": name} for name in self.installed]}).encode()
        self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


class D3TalkUnits(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Tags)
        threading.Thread(target=cls.server.serve_forever, daemon=True).start()
        cls.previous = os.environ.get("OLLAMA_HOST")
        os.environ["OLLAMA_HOST"] = f"127.0.0.1:{cls.server.server_port}"
        cls.bridge = runpy.run_path(str(Path(__file__).parent.parent / "libexec/puzzllm-ollama"))
        cls.folder = tempfile.TemporaryDirectory()
        cls.launcher = Path(cls.folder.name) / "kilix-chat"
        cls.argv_path = Path(cls.folder.name) / "argv"
        cls.launcher.write_text(
            "#!/usr/bin/env python3\n"
            "import sys\n"
            "from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer\n"
            f"open({str(cls.argv_path)!r}, 'w').write('\\n'.join(sys.argv))\n"
            "port = int(sys.argv[sys.argv.index('--port') + 1])\n"
            "class Handler(BaseHTTPRequestHandler):\n"
            "    def log_message(self, *args):\n"
            "        pass\n"
            "    def do_GET(self):\n"
            "        body = b'ok'\n"
            "        self.send_response(200)\n"
            "        self.send_header('Content-Length', '2')\n"
            "        self.end_headers()\n"
            "        self.wfile.write(body)\n"
            "ThreadingHTTPServer(('127.0.0.1', port), Handler).serve_forever()\n")
        cls.launcher.chmod(0o755)

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()
        cls.server.server_close()
        cls.folder.cleanup()
        if cls.previous is None:
            os.environ.pop("OLLAMA_HOST", None)
        else:
            os.environ["OLLAMA_HOST"] = cls.previous

    def test_the_row_is_offered_only_with_d3_2b(self):
        Tags.installed = ["d3:2b", "qwen3.5:4b"]
        self.assertIn("d3-talk-units", self.bridge["offered_models"]())
        Tags.installed = ["qwen3.5:4b"]
        self.assertNotIn("d3-talk-units", self.bridge["offered_models"]())
        with self.assertRaisesRegex(ValueError, "needs the Ollama model d3:2b"):
            self.bridge["run_d3_talk"](self.folder.name, [sys.executable, "-c", "raise SystemExit(0)"])

    def test_pi_is_pointed_at_kilix_chat_d3_talk(self):
        Tags.installed = ["d3:2b"]
        os.environ["PUZZLLM_KILIX_CHAT"] = str(self.launcher)
        try:
            code = self.bridge["run_d3_talk"](
                self.folder.name, [sys.executable, "-c", "raise SystemExit(0)"])
        finally:
            os.environ.pop("PUZZLLM_KILIX_CHAT", None)
        self.assertEqual(code, 0)
        argv = self.argv_path.read_text().splitlines()
        self.assertEqual(argv[argv.index("--model") + 1], "d3-talk:d3:2b")
        self.assertEqual(argv[argv.index("--alias") + 1], "d3-talk-units")
        self.assertIn("serve", argv)


if __name__ == "__main__":
    unittest.main()
