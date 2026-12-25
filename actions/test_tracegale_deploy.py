# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""Tests for tracegale_deploy.py that need no server. server/test/e2e_compose.py runs it against a real one."""

import contextlib
import http.server
import io
import json
import os
import ssl
import tempfile
import threading
import unittest
from pathlib import Path
from unittest import mock

import tracegale_deploy as td


class FakeApi:
    """Answers as the server would, from a list of releases, and records what was asked."""

    def __init__(self, releases, rollouts=(), page=200, stuck=False):
        self.releases = releases
        self.page, self.stuck = page, stuck
        self.rollouts = list(rollouts)
        self.calls = []
        self.base = "https://fleet.test:8444"

    def call(self, method, path, body=None, content_type=None, ok=None):
        self.calls.append((method, path, json.loads(body) if body and content_type == "application/json" else None))
        if method == "POST" and path.startswith("/api/v1/releases"):
            return 201, {"release": self.releases[0]}
        if method == "GET" and path.partition("?")[0] == "/api/v1/releases":
            before = int(td.urllib.parse.parse_qs(path.partition("?")[2]).get("before", ["1000000"])[0])
            left = self.releases if self.stuck else [r for r in self.releases if r["id"] < before]
            answer = {"releases": left[:self.page]}
            if len(left) > self.page:
                answer["next"] = str(left[self.page - 1]["id"])
            return 200, answer
        if method == "GET" and path.startswith("/api/v1/releases/"):
            return 200, {"release": self.releases[0], "rollouts": self.rollouts}
        if method == "POST" and path == "/api/v1/rollouts":
            return 201, {"rollout": {"id": 9, "percent": 100}, "devices_matching": 2}
        if method == "POST" and path.startswith("/api/v1/symbols"):
            return 201, {"symbol_file": {"build_id": "5f0c9d1e2a3b4c5d"}, "crashes_requeued": 2}
        if method == "DELETE":
            return 204, {}
        raise AssertionError(f"unexpected {method} {path}")


def release(id, token=7, hardware="board", live=0):
    return {"id": id, "version": f"1.0.{id}", "hardware": hardware, "size": 10, "deploy_token_id": token, "live_rollouts": live}


def run(argv, env=None):
    out, err = io.StringIO(), io.StringIO()
    with mock.patch.dict(os.environ, env or {}, clear=False), contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        code = td.main(argv)
    return code, out.getvalue() + err.getvalue()


class Arguments(unittest.TestCase):
    def test_the_server_must_be_https(self):
        code, text = run(["--server", "http://fleet.test", "status", "--rollout", "1"], {"TRACEGALE_DEPLOY_TOKEN": "tgd_x"})
        self.assertEqual(code, 1)
        self.assertIn("https://", text)

    def test_the_token_comes_from_the_environment(self):
        code, text = run(["--server", "https://fleet.test", "status", "--rollout", "1"], {"TRACEGALE_DEPLOY_TOKEN": ""})
        self.assertEqual(code, 1)
        self.assertIn("TRACEGALE_DEPLOY_TOKEN", text)

    def test_errors_are_annotations_in_github_actions(self):
        code, text = run(["--server", "ftp://x", "status", "--rollout", "1"], {"GITHUB_ACTIONS": "true", "TRACEGALE_DEPLOY_TOKEN": "t"})
        self.assertEqual(code, 1)
        self.assertTrue(text.startswith("::error::Tracegale:"), text)

    def test_a_missing_image_says_which_file_to_upload(self):
        with mock.patch.object(td, "Api", lambda *a: FakeApi([release(1)])):
            code, text = run(["--server", "https://fleet.test", "deploy", "--image", "/nonexistent.bin", "--hardware", "b"],
                             {"TRACEGALE_DEPLOY_TOKEN": "t"})
        self.assertEqual(code, 1)
        self.assertIn("zephyr.signed.bin", text)


class Certificates(unittest.TestCase):
    def test_an_untrusted_certificate_isnt_tried_again_and_says_what_to_pass(self):
        error = ssl.SSLCertVerificationError(1, "certificate verify failed")
        error.verify_message = "unable to get local issuer certificate"
        api = td.Api("https://fleet.test", "t")
        with mock.patch.object(api.opener, "open", side_effect=td.urllib.error.URLError(error)) as opened:
            with self.assertRaises(td.Failed) as raised:
                api.call("GET", "/api/v1/rollouts")
        self.assertEqual(opened.call_count, 1)
        self.assertIn("server-ca", str(raised.exception))


class Answers(unittest.TestCase):
    """A login gate in front of the server answers with its own sign-in page: said as such, not as a missing field."""

    class Page(io.BytesIO):
        status = 200

        def __enter__(self):
            return self

        def __exit__(self, *_):
            return False

    def test_a_web_page_that_answers_200_points_at_a_login_gate(self):
        api = td.Api("https://fleet.test", "t")
        page = self.Page(b"<!DOCTYPE html><html><body>Sign in</body></html>")
        with mock.patch.object(api.opener, "open", return_value=page):
            with self.assertRaises(td.Failed) as raised:
                api.call("POST", "/api/v1/releases?hardware=b", b"image", "application/octet-stream")
        self.assertIn("login gate", str(raised.exception))

    def test_a_web_page_with_an_error_status_points_at_a_login_gate(self):
        api = td.Api("https://fleet.test", "t")
        error = td.urllib.error.HTTPError("https://fleet.test/api/v1/rollouts", 401, "Unauthorized", {}, io.BytesIO(b"<html>Log in</html>"))
        with mock.patch.object(api.opener, "open", side_effect=error):
            with self.assertRaises(td.Failed) as raised:
                api.call("GET", "/api/v1/rollouts")
        self.assertIn("401", str(raised.exception))
        self.assertIn("login gate", str(raised.exception))

    def test_an_empty_answer_is_fine(self):
        api = td.Api("https://fleet.test", "t")
        with mock.patch.object(api.opener, "open", return_value=self.Page(b"")):
            self.assertEqual(api.call("DELETE", "/api/v1/releases/3"), (200, {}))

    def test_the_token_never_follows_a_redirect(self):
        # The gate redirects to its own host, which would see the token: real servers, since what urllib does by itself is the point.
        seen = []

        class Gate(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                seen.append((self.server.name, self.headers.get("Authorization")))
                self.send_response(302 if self.server.name == "gate" else 200)
                self.send_header("Location", f"http://127.0.0.1:{other.server_port}/sign-in")
                self.send_header("Content-Length", "0")
                self.end_headers()

            do_POST = do_GET

            def log_message(self, *_):
                pass

        with http.server.HTTPServer(("127.0.0.1", 0), Gate) as gate, http.server.HTTPServer(("127.0.0.1", 0), Gate) as other:
            gate.name, other.name = "gate", "other"
            for server in (gate, other):
                threading.Thread(target=server.serve_forever, daemon=True).start()
            api = td.Api("https://fleet.test", "secret")
            api.base = f"http://127.0.0.1:{gate.server_port}"
            for method in ("GET", "POST"):
                with self.assertRaises(td.Failed) as raised:
                    api.call(method, "/api/v1/rollouts", b"{}" if method == "POST" else None)
                self.assertIn("login gate", str(raised.exception))
            gate.shutdown()
            other.shutdown()
        self.assertEqual(seen, [("gate", "Bearer secret")] * 2)


class Deploy(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.image = Path(self.dir.name) / "zephyr.signed.bin"
        self.image.write_bytes(b"image")
        self.outputs = Path(self.dir.name) / "outputs"
        self.outputs.write_text("")

    def tearDown(self):
        self.dir.cleanup()

    def deploy(self, api, *extra):
        with mock.patch.object(td, "Api", lambda *a: api):
            return run(["--server", "https://fleet.test", "deploy", "--image", str(self.image), "--hardware", "board", *extra],
                       {"TRACEGALE_DEPLOY_TOKEN": "t", "GITHUB_OUTPUT": str(self.outputs)})

    def test_a_rollout_replaces_the_last_one_and_gives_its_ids(self):
        api = FakeApi([release(3)])
        code, text = self.deploy(api, "--cohort", "bench")
        self.assertEqual(code, 0, text)
        started = [c for c in api.calls if c[1] == "/api/v1/rollouts"]
        self.assertEqual(started[0][2], {"release_id": 3, "cohort": "bench", "percent": 100, "replace": True})
        self.assertIn("rollout-id=9\n", self.outputs.read_text())
        self.assertIn("rollout-url=https://fleet.test:8444/rollouts/9\n", self.outputs.read_text())

    def test_keep_others_leaves_earlier_rollouts(self):
        api = FakeApi([release(3)])
        self.deploy(api, "--cohort", "bench", "--keep-others", "--percent", "20")
        started = [c for c in api.calls if c[1] == "/api/v1/rollouts"]
        self.assertEqual(started[0][2]["replace"], False)
        self.assertEqual(started[0][2]["percent"], 20)
        self.assertNotIn("pause_after_failures", started[0][2])

    def test_pause_after_failures_is_sent_when_asked(self):
        api = FakeApi([release(3)])
        self.deploy(api, "--cohort", "bench", "--pause-after-failures", "3")
        started = [c for c in api.calls if c[1] == "/api/v1/rollouts"]
        self.assertEqual(started[0][2]["pause_after_failures"], 3)

    def test_without_a_cohort_it_only_uploads(self):
        api = FakeApi([release(3)])
        code, _ = self.deploy(api)
        self.assertEqual(code, 0)
        self.assertFalse([c for c in api.calls if c[1] == "/api/v1/rollouts"])

    def test_old_releases_of_its_own_are_deleted_past_the_newest_few(self):
        # Newest first: 9 is this upload. 5 has a live rollout, 4 is another token's, 3 is other hardware's.
        releases = [release(9), release(8), release(7), release(6), release(5, live=1), release(4, token=1), release(3, hardware="other"),
                    release(2), release(1)]
        api = FakeApi(releases)
        code, text = self.deploy(api, "--keep", "3")
        self.assertEqual(code, 0, text)
        deleted = sorted(int(c[1].rsplit("/", 1)[1]) for c in api.calls if c[0] == "DELETE")
        self.assertEqual(deleted, [1, 2, 6])

    def test_a_release_a_person_uploaded_isnt_pruned_for(self):
        api = FakeApi([release(9, token=None), release(8, token=None)])
        self.deploy(api, "--keep", "1")
        self.assertFalse([c for c in api.calls if c[0] == "DELETE"])

    def test_the_elf_file_is_uploaded_first(self):
        elf = Path(self.dir.name) / "zephyr.elf"
        elf.write_bytes(b"\x7fELF")
        api = FakeApi([release(3)])
        code, text = self.deploy(api, "--cohort", "bench", "--elf", str(elf))
        self.assertEqual(code, 0, text)
        self.assertEqual(api.calls[0][1], "/api/v1/symbols?name=zephyr.elf")
        self.assertIn("2 waiting crashes queued", text)

    def test_a_missing_elf_file_starts_nothing(self):
        api = FakeApi([release(3)])
        code, text = self.deploy(api, "--cohort", "bench", "--elf", "/nonexistent.elf")
        self.assertEqual(code, 1)
        self.assertIn("zephyr.elf", text)
        self.assertFalse(api.calls)

    def test_every_page_of_the_releases_is_read_before_old_ones_go(self):
        api = FakeApi([release(id) for id in range(9, 0, -1)], page=2)
        code, text = self.deploy(api, "--keep", "3")
        self.assertEqual(code, 0, text)
        self.assertEqual(sorted(int(c[1].rsplit("/", 1)[1]) for c in api.calls if c[0] == "DELETE"), [1, 2, 3, 4, 5, 6])

    def test_a_server_that_repeats_a_page_doesnt_hold_the_job_up(self):
        api = FakeApi([release(9), release(8)], page=1, stuck=True)
        code, text = self.deploy(api, "--keep", "1")
        self.assertEqual(code, 0, text)
        self.assertLess(len(api.calls), 6)


if __name__ == "__main__":
    unittest.main()
