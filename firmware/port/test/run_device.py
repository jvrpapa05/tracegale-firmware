#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""End-to-end test of the example device in firmware/port/posix, against the specification's test server over real TLS.

Usage: run_device.py <build folder of firmware/port/posix>

It creates throwaway credentials, which are never stored in the repository. The build folder is configured again for the enrollment
key it makes, and put back at the end.
"""
import os
import re
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1] / "tests" / "e2e"))
import run_e2e as e2e  # noqa: E402

WIRE = HERE.parents[2] / "tools" / "wire"
CONNECTED = "checked in\n"


class Device:
    """The example, with its storage in a folder. What it prints is in output."""

    def __init__(self, exe, state, args=(), extra_env=None):
        state.mkdir(exist_ok=True)
        self.output = ""
        self.proc = subprocess.Popen([str(exe), *map(str, args)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1,
                                     env=dict(os.environ, TRACEGALE_PORT_FOLDER=str(state), **(extra_env or {})))
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self.proc.stdout:
            self.output += line

    def expect(self, pattern, seconds=20):
        end = time.time() + seconds
        while time.time() < end:
            found = re.search(pattern, self.output)
            if found:
                return found
            if self.proc.poll() is not None:
                break
            time.sleep(0.05)
        raise AssertionError(f"{pattern!r} never came. The device said:\n{self.output}")

    def stop(self):
        self.proc.kill()
        self.proc.wait()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.stop()


def configure(build, conf="", options=()):
    for command in (["cmake", str(build), f"-DTRACEGALE_CONF={conf}", *options], ["cmake", "--build", str(build)]):
        done = subprocess.run(command, capture_output=True, text=True)
        assert done.returncode == 0, done.stdout[-3000:] + done.stderr[-3000:]


def main():
    build = Path(sys.argv[1]).resolve()
    exe = build / "device"
    passed = []
    configure(build)
    with tempfile.TemporaryDirectory(prefix="tg-port-") as tmp:
        folder = Path(tmp)
        port = e2e.free_port()
        creds = folder / "creds"
        subprocess.run([sys.executable, str(WIRE / "make_creds.py"), str(creds), "--port", str(port)], check=True, capture_output=True)
        subprocess.run(["openssl", "x509", "-in", str(creds / "ca.pem"), "-outform", "DER", "-out", str(folder / "ca.der")], check=True)
        subprocess.run(["openssl", "pkcs8", "-topk8", "-nocrypt", "-in", str(creds / "device.key"), "-outform", "DER", "-out",
                        str(folder / "device.key.der")], check=True)
        files = [folder / "ca.der", creds / "device.der", folder / "device.key.der"]
        state = folder / "state"

        for start in (1, 2):
            done = subprocess.run([str(exe), "check"], capture_output=True, text=True, timeout=60,
                                  env=dict(os.environ, TRACEGALE_PORT_FOLDER=str(folder)))
            assert done.returncode == 0 and "The port passed" in done.stderr and f"this is number {start}," in done.stderr, done.stderr
        passed.append("the port's own check finds nothing wrong, and its storage lasts from one start to the next")

        server = e2e.Server(folder, port, "creds")
        try:
            with Device(exe, state, ["localhost", port, *files]) as device:
                device.expect(CONNECTED)
            stats = server.stats()
            assert stats["malformed"] == 0 and stats["hello_build_ids"] == [e2e.elf_build_id(exe)], stats
            passed.append("it checks in over TLS, and tells its build ID")
            done = subprocess.run([str(exe), "check"], capture_output=True, text=True, timeout=120,
                                  env=dict(os.environ, TRACEGALE_PORT_FOLDER=str(state)))
            assert done.returncode == 0 and "Connection: it passed" in done.stderr, done.stderr
            assert server.stats()["malformed"] == 0, server.stats()
            passed.append("the check of a connection finds nothing wrong: every byte value, the largest message, and a wrong CA refused")
            for kept in state.iterdir():
                assert kept.stat().st_mode & 0o077 == 0, f"{kept.name} can be read by others"
            with Device(exe, state) as device:
                device.expect(CONNECTED)
                passed.append("started again, it needs nothing but its storage, which only its owner can read")
        finally:
            server.stop()

        # Someone else's server at the same address.
        for kind, what in (("name", "for another name"), ("ca", "from another CA"), ("device", "that a device has")):
            server = e2e.Server(folder, port, "creds", ("--impostor", kind))
            try:
                with Device(exe, folder / f"state-{kind}", ["localhost", port, *files]) as device:
                    # 4 is TRACEGALE_ERR_TLS.
                    device.expect("failed with error 4")
                    assert CONNECTED not in device.output, device.output
                assert server.stats()["refused"] > 0 and server.stats()["connections"] == 0, server.stats()
                passed.append(f"a server with a certificate {what} is refused before anything is sent")
            finally:
                server.stop()

        # Enrollment: the token given when the program starts, and a person's approval.
        try:
            configure(build, creds / "tracegale.conf")
            server = e2e.Server(folder, port, "creds", ("--approve-after", "1"))
            try:
                token = {"TRACEGALE_ENROLL_TOKEN": (creds / "token.txt").read_text().strip()}
                with Device(exe, folder / "state-enroll", [], token) as device:
                    device.expect("waits for approval")
                    device.expect("enrolled\n", 60)
                    device.expect(CONNECTED, 60)
                stats = server.stats()
                assert stats["malformed"] == 0 and stats["enroll_requests"] == 2 and len(stats["enrolled"]) == 1, stats
                kept = {p.name for p in (folder / "state-enroll").iterdir()}
                assert not kept & {"tracegale-enroll-token", "tracegale-enroll-key"}, kept
                passed.append("with an enrollment token it makes its own key, waits for approval, and forgets the token")
            finally:
                server.stop()
        finally:
            configure(build)
    for line in passed:
        print(f"PASS {line}")
    print(f"All {len(passed)} checks of the example without Zephyr passed.")


if __name__ == "__main__":
    main()
