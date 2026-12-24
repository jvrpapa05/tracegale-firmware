# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""A whole device conversation with the test server over HTTPS, and each fault it can be asked for."""
import hashlib
import http.client
import json
import re
import socket
import ssl
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

import make_creds
import tracegale_wire as wire

HERE = Path(__file__).parent
IMAGE = bytes(i * 7 & 0xFF for i in range(5000))


class Conversation(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.creds = Path(cls.tmp.name)
        make_creds.make_all(cls.creds, "localhost")
        (cls.creds / "image.bin").write_bytes(IMAGE)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def serve(self, *extra):
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            self.port = s.getsockname()[1]
        self.state = self.creds / "state.json"
        proc = subprocess.Popen([sys.executable, str(HERE / "spec_server.py"), "https", str(self.port), str(self.creds), str(self.state),
                                 "--image", str(self.creds / "image.bin"), *extra])
        self.addCleanup(proc.wait)
        self.addCleanup(proc.terminate)
        for _ in range(100):
            with socket.socket() as s:
                if s.connect_ex(("127.0.0.1", self.port)) == 0:
                    return
            time.sleep(0.1)
        self.fail("the test server didn't start")

    def send(self, name, kind, body):
        """One message on a connection of its own, as the named credentials. Returns the reply's type and body."""
        context = ssl.create_default_context(cafile=self.creds / "ca.pem")
        context.load_cert_chain(self.creds / f"{name}.pem", self.creds / f"{name}.key")
        connection = http.client.HTTPSConnection("localhost", self.port, context=context, timeout=10)
        try:
            connection.request("POST", "/v1/m", wire.encode(kind, 5, body))
            _, reply, ident, fields = wire.decode(connection.getresponse().read())
        finally:
            connection.close()
        self.assertIn(ident, (0, 5))
        return reply, fields

    def new_key(self, name):
        make_creds.openssl("ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", self.creds / f"{name}.key")
        return make_creds.public_key(self.creds / f"{name}.key")

    def stats(self):
        return json.loads(self.state.read_text())

    def test_enroll_check_in_and_update(self):
        self.serve()
        public = self.new_key("board")
        kind, fields = self.send("claim", 30, {0: "SN-1", 1: "my_board", 2: public})
        self.assertEqual(kind, 31)
        self.assertRegex(fields[0], "^dev-[0-9a-f]{32}$")
        # The same request again gets the same certificate, so a lost reply is harmless.
        self.assertEqual(self.send("claim", 30, {0: "SN-1", 1: "my_board", 2: public}), (31, fields))
        (self.creds / "board.pem").write_bytes(make_creds.openssl("x509", "-inform", "DER", data=fields[1]))

        # From here on it connects as itself, which only works if the certificate is for its key.
        self.assertEqual(self.send("board", 1, {0: "1.0.0", 1: b"", 2: "my_board", 3: 0, 4: 1024}), (2, {0: 1}))
        kind, offer = self.send("board", 20, {0: "1.0.0", 1: b"", 2: "my_board"})
        self.assertEqual((kind, offer[1], offer[5]), (21, len(IMAGE), hashlib.sha256(IMAGE).digest()))
        got = b""
        while len(got) < offer[1]:
            kind, data = self.send("board", 22, {0: offer[0], 1: len(got), 2: 1024})
            self.assertEqual((kind, data[1]), (23, len(got)))
            got += data[2]
        self.assertEqual(got, IMAGE)
        self.assertEqual(self.send("board", 24, {0: offer[0], 1: 1}), (2, {}))
        self.assertEqual([(e["serial"], e["device"]) for e in self.stats()["enrolled"]], [("SN-1", fields[0])])

    def test_approval(self):
        self.serve("--approve-after", "2", "--retry-after", "7")
        ask = {0: "SN-2", 1: "my_board", 2: self.new_key("held")}
        self.assertEqual([self.send("claim", 30, ask) for _ in range(2)], [(3, {0: 14, 1: 7})] * 2)
        self.assertEqual(self.send("claim", 30, ask)[0], 31)

    def test_a_known_serial_with_a_new_key_waits(self):
        self.serve()
        first = self.send("claim", 30, {0: "SN-3", 1: "my_board", 2: self.new_key("first")})[1]
        ask = {0: "SN-3", 1: "my_board", 2: self.new_key("second")}
        self.assertEqual(self.send("claim", 30, ask), (3, {0: 14, 1: 1}))
        kind, fields = self.send("claim", 30, ask)
        self.assertEqual((kind, fields[0]), (31, first[0]))
        self.assertNotEqual(fields[1], first[1])

    def test_refusals(self):
        self.serve()
        good = {0: "SN-4", 1: "my_board", 2: self.new_key("other")}
        self.assertEqual(self.send("claim", 1, {0: "1.0.0"}), (3, {0: 11}), "an enrollment key isn't a device")
        self.assertEqual(self.send("claim", 30, {0: "SN-4"}), (3, {0: 4}))
        self.assertEqual(self.send("claim", 30, {**good, 0: "has a space"}), (3, {0: 1}))
        self.assertEqual(self.send("claim", 30, {**good, 2: b"\x04" + b"\x01" * 64}), (3, {0: 1}), "not a point on the curve")
        self.assertEqual(self.send("claim", 30, good)[0], 31, "a refused request leaves the serial free")

    def test_faults(self):
        self.serve("--fault", "busy@1", "--fault", "drop@2", "--fault", "damage@3", "--fault", "abort@4")
        piece = {0: 3, 1: 0, 2: 100}
        self.assertEqual(self.send("device", 1, {0: "1.0.0"}), (3, {0: 12, 1: 1}))
        self.assertEqual(self.send("device", 22, piece)[1][2], IMAGE[:100])
        with self.assertRaises((http.client.RemoteDisconnected, ConnectionResetError, ssl.SSLEOFError)):
            self.send("device", 22, piece)
        damaged = self.send("device", 22, piece)[1][2]
        self.assertEqual((damaged[:99], damaged[99] ^ 0xFF), (IMAGE[:99], IMAGE[99]))
        self.assertEqual(self.send("device", 22, piece), (3, {0: 9}))
        self.assertEqual(self.send("device", 20, {0: "1.0.0"}), (2, {}), "nothing is offered after a rollout ended")
        self.assertEqual(self.stats()["faults"], ["busy@1", "drop@2", "damage@3", "abort@4"])

    def handshake(self, check_name=True, verify=True):
        """Connects as the device, and says whether the server was taken for the right one."""
        context = ssl.create_default_context(cafile=self.creds / "ca.pem")
        context.load_cert_chain(self.creds / "device.pem", self.creds / "device.key")
        context.check_hostname = check_name
        if not verify:
            context.verify_mode = ssl.CERT_NONE
        try:
            with socket.create_connection(("localhost", self.port), timeout=10) as raw, context.wrap_socket(raw, server_hostname="localhost"):
                return True
        except ssl.SSLError:
            return False

    def test_impostors(self):
        # Which ones a client takes that doesn't check names, as with some modems: the reason there are three.
        for kind, without_names in (("name", True), ("ca", False), ("device", False)):
            with self.subTest(kind):
                self.serve("--impostor", kind)
                self.assertFalse(self.handshake(), "a client that verifies refuses it")
                time.sleep(0.3)
                stats = json.loads(self.state.read_text())
                self.assertEqual((stats["connections"], stats["refused"]), (0, 1))
                self.assertEqual(self.handshake(check_name=False), without_names)
                self.assertTrue(self.handshake(check_name=False, verify=False), "one that verifies nothing takes it")
                time.sleep(0.3)
                self.assertEqual(json.loads(self.state.read_text())["connections"], 1 + without_names)
                self.state.unlink()

    def test_the_build_file_and_token(self):
        conf = (self.creds / "tracegale.conf").read_text()
        self.assertTrue(all(line.startswith("#") or re.fullmatch(r'CONFIG_[A-Z0-9_]+=(y|[0-9]+|"[^"\\]*")', line) for line in conf.splitlines()), conf)
        self.assertRegex((self.creds / "token.txt").read_text(), r"^tge_[A-Za-z0-9_-]{43}\n$")


if __name__ == "__main__":
    unittest.main()
