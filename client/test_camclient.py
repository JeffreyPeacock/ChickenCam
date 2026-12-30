"""Tests camclient against a simulated camera. It needs no hardware."""

import json
import os
import pathlib
import subprocess
import tempfile
import threading
import time
import unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

CLIENT = pathlib.Path(__file__).resolve().parent / "camclient"
STATUS = {"uptime_s": 1, "text": 'a{b,c:"d\\', "list": [1, -2.5], "empty": {},
          "camera": {"size": "640x480", "night": None}}
FRAME = b"\xff\xd8" + b"\r\n\r\nContent-Length: 9\r\n" * 500 + b"\xff\xd9"


class Camera(BaseHTTPRequestHandler):
    frames = [FRAME] * 20
    stream_status = 200
    requests = []

    def log_message(self, *args):
        pass

    def answer(self, status, body):
        self.send_response(status)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        Camera.requests.append(("GET", self.path))
        if self.path == "/status":
            self.answer(200, json.dumps(STATUS, separators=(",", ":")).encode())
        elif Camera.stream_status != 200:
            self.answer(Camera.stream_status, b"the stream already has a client\n")
        else:
            self.send_response(200)
            self.end_headers()
            for frame in Camera.frames:
                self.wfile.write(
                    b"--frame\r\nContent-Type: image/jpeg\r\n"
                    b"Content-Length: %d\r\n\r\n" % len(frame) + frame + b"\r\n")

    def do_POST(self):
        Camera.requests.append(("POST", self.path))
        if "bad" in self.path:
            self.answer(400, b'{"error":"unknown setting"}')
        else:
            self.answer(200, b'{"quality":20}')


class ClientTest(unittest.TestCase):
    def setUp(self):
        Camera.frames = [FRAME] * 20
        Camera.stream_status = 200
        Camera.requests = []
        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Camera)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)

    def run_client(self, *args):
        port = str(self.server.server_address[1])
        return subprocess.run(
            [CLIENT, "--control-port", port, "--stream-port", port, *args],
            capture_output=True, text=True, timeout=20, check=False)

    def test_status_is_formatted(self):
        result = self.run_client("127.0.0.1", "status")
        self.assertEqual(result.returncode, 0)
        self.assertEqual(json.loads(result.stdout), STATUS)
        self.assertIn('\n  "uptime_s": 1,\n', result.stdout)
        self.assertIn('\n  "camera": {\n    "size": "640x480",\n', result.stdout)

    def test_set_sends_all_settings(self):
        result = self.run_client("127.0.0.1", "set", "quality=20", "size=640x480")
        self.assertEqual(result.returncode, 0)
        self.assertEqual(Camera.requests, [("POST", "/set?quality=20&size=640x480")])

    def test_refused_setting(self):
        result = self.run_client("127.0.0.1", "set", "bad=1")
        self.assertEqual(result.returncode, 1)
        self.assertIn("unknown setting", result.stderr)

    def test_unknown_command_sends_nothing(self):
        self.assertEqual(self.run_client("127.0.0.1", "jump").returncode, 1)
        self.assertEqual(Camera.requests, [])

    def test_stream_saves_exact_frames(self):
        with tempfile.TemporaryDirectory() as directory:
            result = self.run_client("--save", directory, "127.0.0.1", "stream")
            files = sorted(pathlib.Path(directory).iterdir())
            self.assertEqual(len(files), 20)
            self.assertTrue(all(f.read_bytes() == FRAME for f in files))
        self.assertEqual(result.returncode, 0)
        self.assertIn("20 frames", result.stdout)

    def test_damaged_frame_is_reported(self):
        Camera.frames = [FRAME, FRAME[:-2] + b"xx", FRAME]
        result = self.run_client("127.0.0.1", "stream")
        self.assertEqual(result.returncode, 1)
        self.assertIn("1 damaged", result.stdout)

    def test_second_client_is_refused(self):
        Camera.stream_status = 503
        result = self.run_client("127.0.0.1", "stream")
        self.assertEqual(result.returncode, 1)
        self.assertIn("already has a client", result.stderr)

    def test_view_connects_again(self):
        # Each connection ends after 20 frames. A stand-in replaces ffplay.
        with tempfile.TemporaryDirectory() as directory:
            player = pathlib.Path(directory) / "ffplay"
            player.write_text("#!/bin/sh\nexec cat >/dev/null\n")
            player.chmod(0o755)
            port = str(self.server.server_address[1])
            process = subprocess.Popen(
                [CLIENT, "--stream-port", port, "127.0.0.1", "view"],
                env={**os.environ, "PATH": f"{directory}:{os.environ['PATH']}"},
                stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
            time.sleep(2.5)
            output, _ = process.communicate("quit\n", timeout=10)
        self.assertEqual(process.returncode, 0)
        self.assertGreaterEqual(Camera.requests.count(("GET", "/stream")), 2)
        self.assertIn("trying again", output)
        self.assertIn("connected again", output)

    def test_no_camera(self):
        result = self.run_client("--control-port", "1", "127.0.0.1", "status")
        self.assertEqual(result.returncode, 1)
        self.assertIn("cannot connect", result.stderr)


if __name__ == "__main__":
    unittest.main()
