#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""A test server following docs/protocol/README.md, for tests and measurements. It isn't the product's server.

Usage: spec_server.py <http|https|mqtt> <port> <creds-dir> <state-file> [--listen ADDRESS] [--chunk-max N]
                      [--image FILE [--image-version V] [--image-ref N] [--data-delay SECONDS]]
                      [--approve-after N] [--retry-after SECONDS] [--fault KIND@N ...] [--impostor name|ca|device]

Credentials come from make_creds.py. The state file gets counts of what happened, as JSON.

With --image, it offers that file as an update the way the product's server does: it sets the "pending" bit, answers
IMG_CHECK with an offer, and stops offering to a device that installed the image, refused it for good, or failed it
three times. Without it, IMG_CHECK always gets an offer of a made-up image, for measurements.

Enrollment, over https or mqtt: a new serial gets its certificate at once. With --approve-after N, it first gets
pending_approval N times. A known serial with a new key always does, at least once, as on the product's server.

Faults, each once, to check that a device recovers:
  drop@N    the connection closes, unanswered, at the Nth IMG_GET
  damage@N  the Nth IMG_DATA has one wrong byte
  abort@N   the rollout ends at the Nth IMG_GET, which gets unknown_image; after that nothing is offered
  busy@N    the Nth message, of any type, gets server_busy

With --impostor, over https, it's someone else's server at your server's address, which a device must refuse: "refused" in the
state file counts the devices that did, during the TLS handshake, and "connections" those that didn't. Its certificate is
  name      from the right CA, for another server's name
  ca        for the right name, from another CA
  device    one that a device has, from the right CA as well
"""
import argparse
import hashlib
import json
import os
import re
import secrets
import ssl
import subprocess
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_creds  # noqa: E402
import tracegale_wire as wire  # noqa: E402

IMAGE = bytes(((i * 31) ^ (i >> 8)) & 0xFF for i in range(64 * 1024))
IMAGE_REF = 3
ERROR, ACK, STATUS, OFFER, DATA, ENROLL, ENROLLED = 3, 2, 12, 21, 23, 30, 31
NOT_AUTHORIZED, SERVER_BUSY, PENDING_APPROVAL = 11, 12, 14
FAULTS = ("drop", "damage", "abort", "busy")
SERIAL = re.compile(r"[!-~]{1,64}")


def parse_fault(text):
    kind, _, at = text.partition("@")
    if kind not in FAULTS or not at.isdigit() or int(at) < 1:
        raise argparse.ArgumentTypeError(f"{text!r} isn't one of {', '.join(FAULTS)}, then @ and a number from 1")
    return kind, int(at)


class Server:
    """All protocol behaviour. Transfers are found by device and hash, as the specification says."""

    def __init__(self, state_file, chunk_max, image=None, image_ref=IMAGE_REF, data_delay=0, *, image_version="1.3.0", creds=None,
                 approve_after=0, retry_after=1, faults=()):
        self.state_file = state_file
        self.image_version = image_version
        # Enrollment: the folder with the CA, and each serial's record.
        self.creds = creds
        self.approve_after = approve_after
        self.retry_after = retry_after
        self.enrolled = {}
        self.faults = set(faults)
        self.aborted = False
        self.chunk_max = chunk_max
        # A rollout of one image, when a file is given.
        self.rollout = image is not None
        self.image = image if self.rollout else IMAGE
        self.image_ref = image_ref
        self.data_delay = data_delay
        self.image_failures = {}
        self.image_done = set()
        self.transfers = {}
        self.lock = threading.Lock()
        self.stats = {"connections": 0, "refused": 0, "messages": 0, "malformed": 0, "repeated_chunks": 0, "resumed": 0, "transfers_verified": 0,
                      "hash_failures": 0, "completed": [], "hello_build_ids": [], "image_checks": 0, "image_gets": 0,
                      "image_bytes": 0, "image_results": [], "sni": [], "enroll_requests": 0, "enrolled": [], "faults": []}
        self.save()

    def save(self):
        # Replaced in one step, so a test that reads it never finds half a file.
        partial = Path(f"{self.state_file}.partial")
        partial.write_text(json.dumps(self.stats))
        os.replace(partial, self.state_file)

    def error(self, ident, code, retry_after=None):
        return wire.encode(ERROR, ident, {0: code} if retry_after is None else {0: code, 1: retry_after})

    def fault(self, kind, count):
        """True if this fault was asked for at this count. The state file then says that it happened."""
        if (kind, count) not in self.faults:
            return False
        self.stats["faults"].append(f"{kind}@{count}")
        return True

    def status(self, ident, xfer):
        return wire.encode(STATUS, ident, {0: xfer["id"], 1: len(xfer["data"]), 2: self.chunk_max,
                                           3: xfer["complete"]})

    def handle(self, device, raw):
        """The reply to a message, or None to close the connection without one."""
        try:
            _version, kind, ident, body = wire.decode(raw)
        except wire.WireError:
            with self.lock:
                self.stats["malformed"] += 1
                self.save()
            return self.error(0, 1)
        with self.lock:
            self.stats["messages"] += 1
            if self.fault("busy", self.stats["messages"]):
                reply = self.error(ident, SERVER_BUSY, self.retry_after)
            elif device.startswith("enroll-"):
                # An enrollment key isn't a device: it may only ask for a device's certificate.
                reply = self.enroll(ident, body) if kind == ENROLL else self.error(ident, NOT_AUTHORIZED)
            else:
                reply = self.dispatch(device, kind, ident, body)
            self.save()
            return reply

    def dispatch(self, device, kind, ident, body):
        if kind == 1 and isinstance(body.get(1), bytes) and body[1].hex() not in self.stats["hello_build_ids"]:
            self.stats["hello_build_ids"].append(body[1].hex())
        if kind == 24:
            self.img_result(device, body)
        if kind in (1, 4, 24):
            return self.ack(device, ident)
        if kind == 10:
            return self.xfer_start(device, ident, body)
        if kind == 11:
            return self.xfer_chunk(device, ident, body)
        if kind == 20:
            self.stats["image_checks"] += 1
            if self.aborted or (self.rollout and device in self.image_done):
                return self.ack(device, ident)
            return wire.encode(OFFER, ident, {0: self.image_ref, 1: len(self.image), 2: 0, 4: self.image_version,
                                              5: hashlib.sha256(self.image).digest()})
        if kind == 22:
            return self.img_get(ident, body)
        return self.error(ident, 3)

    def enroll(self, ident, body):
        self.stats["enroll_requests"] += 1
        if not all(k in body for k in (0, 1, 2)):
            return self.error(ident, 4)
        serial, hardware, public = body[0], body[1], body[2]
        if not (isinstance(serial, str) and SERIAL.fullmatch(serial) and isinstance(hardware, str) and 0 < len(hardware) <= 64
                and isinstance(public, bytes) and len(public) == 65 and public[0] == 4):
            return self.error(ident, 1)
        record = self.enrolled.setdefault(serial, {"id": f"dev-{secrets.token_hex(16)}", "public": None, "pending": None, "waits": 0,
                                                   "cert": None})
        if record["public"] != public:
            if record["pending"] != public:
                # A known device's new key waits whatever the setting, or the token alone could take over a device.
                record["pending"] = public
                record["waits"] = max(self.approve_after, 1) if record["public"] else self.approve_after
            if record["waits"] > 0:
                record["waits"] -= 1
                return self.error(ident, PENDING_APPROVAL, self.retry_after)
            try:
                record["cert"] = make_creds.issue(self.creds, record["id"], public)
            except subprocess.CalledProcessError:
                # openssl refuses a point that isn't on the curve.
                return self.error(ident, 1)
            record["public"], record["pending"] = public, None
            self.stats["enrolled"].append({"serial": serial, "hardware": hardware, "device": record["id"]})
        # The same key again gets the same certificate, so a lost reply is harmless.
        return wire.encode(ENROLLED, ident, {0: record["id"], 1: record["cert"]})

    def ack(self, device, ident):
        """Bit 0 of "pending" tells a device to ask for its update."""
        if self.rollout and not self.aborted and device not in self.image_done:
            return wire.encode(ACK, ident, {0: 1})
        return wire.encode(ACK, ident, {})

    def img_result(self, device, body):
        outcome = body.get(1)
        self.stats["image_results"].append({"device": device, "image_ref": body.get(0), "outcome": outcome})
        if body.get(0) != self.image_ref:
            return
        # 1 is installed, 2 to 4 may work at another try, and the rest never will.
        if outcome in (2, 3, 4):
            self.image_failures[device] = self.image_failures.get(device, 0) + 1
        if outcome not in (2, 3, 4) or self.image_failures[device] >= 3:
            self.image_done.add(device)

    def xfer_start(self, device, ident, body):
        if not all(k in body for k in (0, 1, 2)):
            return self.error(ident, 4)
        key = (device, body[2])
        xfer = self.transfers.get(key)
        if xfer is None:
            xfer = {"id": len(self.transfers) + 1, "total": body[1], "sha": body[2], "data": bytearray(),
                    "complete": False, "device": device, "kind": body[0], "build_id": body.get(3, b""), "flags": body.get(4, 0)}
            self.transfers[key] = xfer
        elif xfer["data"]:
            self.stats["resumed"] += 1
        return self.status(ident, xfer)

    def xfer_chunk(self, device, ident, body):
        if not all(k in body for k in (0, 1, 2)):
            return self.error(ident, 4)
        if len(body[2]) > self.chunk_max:
            return self.error(ident, 5)
        xfer = next((x for x in self.transfers.values() if x["id"] == body[0] and x["device"] == device), None)
        if xfer is None:
            return self.error(ident, 8)
        # A repeat or a gap changes nothing, and the reply tells the device where to continue.
        if body[1] != len(xfer["data"]) or xfer["complete"]:
            self.stats["repeated_chunks"] += 1
            return self.status(ident, xfer)
        xfer["data"] += body[2]
        if len(xfer["data"]) >= xfer["total"]:
            if hashlib.sha256(xfer["data"]).digest() != xfer["sha"]:
                self.stats["hash_failures"] += 1
                del self.transfers[(device, xfer["sha"])]
                return self.error(ident, 7)
            xfer["complete"] = True
            self.stats["transfers_verified"] += 1
            # Tests read what arrived from here.
            self.stats["completed"].append({"kind": xfer["kind"], "data": bytes(xfer["data"]).hex(),
                                            "build_id": xfer["build_id"].hex(), "flags": xfer["flags"]})
        return self.status(ident, xfer)

    def img_get(self, ident, body):
        if self.aborted or body.get(0) != self.image_ref:
            return self.error(ident, 9)
        offset, length = body.get(1, -1), body.get(2, 0)
        if not 0 <= offset < len(self.image) or length <= 0:
            return self.error(ident, 6)
        data = self.image[offset:offset + min(length, self.chunk_max)]
        self.stats["image_gets"] += 1
        if self.fault("abort", self.stats["image_gets"]):
            self.aborted = True
            return self.error(ident, 9)
        if self.fault("drop", self.stats["image_gets"]):
            return None
        if self.fault("damage", self.stats["image_gets"]):
            data = data[:-1] + bytes([data[-1] ^ 0xFF])
        self.stats["image_bytes"] += len(data)
        if self.data_delay:
            time.sleep(self.data_delay)
        return wire.encode(DATA, ident, {0: self.image_ref, 1: offset, 2: data})


def serve_http(server, listen, port, context):
    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"
        disable_nagle_algorithm = True
        timeout = 60

        def setup(self):
            what = "connections"
            try:
                if context is not None:
                    self.request.do_handshake()
            except ssl.SSLEOFError:
                # Nobody there, such as a test that only looks whether the port is open.
                what = None
                raise
            except ssl.SSLError:
                what = "refused"
                raise
            finally:
                if what:
                    with server.lock:
                        server.stats[what] += 1
                        server.save()
            super().setup()

        def device(self):
            if context is None:
                return "psk-device"
            subject = dict(item[0] for item in self.request.getpeercert()["subject"])
            return subject["commonName"]

        def do_POST(self):
            length = int(self.headers.get("Content-Length", 0))
            if self.path != "/v1/m" or length > wire.MAX_MESSAGE:
                self.send_error(404)
                return
            raw = self.rfile.read(length)
            if len(raw) != length:
                self.close_connection = True
                return
            reply = server.handle(self.device(), raw)
            if reply is None:
                self.close_connection = True
                return
            # Only what HTTP requires, so the cost measured is close to a server tuned for this.
            self.wfile.write(b"HTTP/1.1 200 OK\r\nContent-Type: application/vnd.tracegale+cbor\r\nContent-Length: "
                             + str(len(reply)).encode() + b"\r\n\r\n" + reply)

        def log_message(self, *args):
            pass

    class Quiet(ThreadingHTTPServer):
        daemon_threads = True

        def handle_error(self, request, client_address):
            pass

    httpd = Quiet((listen, port), Handler)
    if context is not None:
        httpd.socket = context.wrap_socket(httpd.socket, server_side=True, do_handshake_on_connect=False)
    httpd.serve_forever()


def serve_mqtt(server, port):
    import paho.mqtt.client as mqtt

    def on_message(client, _userdata, msg):
        device = msg.topic.split("/")[2]
        reply = server.handle(device, msg.payload)
        if reply is not None:
            client.publish(f"tg/v1/{device}/down", reply, qos=1)

    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="tracegale-server")
    client.on_message = on_message
    client.max_inflight_messages_set(1000)
    client.connect("127.0.0.1", port)
    client.subscribe("tg/v1/+/up", qos=1)
    client.loop_forever()


def main():
    p = argparse.ArgumentParser(description="A test server for device code. See the top of this file.")
    p.add_argument("mode", choices=["http", "https", "mqtt"])
    p.add_argument("port", type=int)
    p.add_argument("creds", type=Path)
    p.add_argument("state")
    p.add_argument("--chunk-max", type=int, default=4096)
    p.add_argument("--image", type=Path)
    p.add_argument("--image-ref", type=int, default=IMAGE_REF)
    p.add_argument("--data-delay", type=float, default=0)
    p.add_argument("--listen", default="127.0.0.1", help="the address to listen on, for a device on the network")
    p.add_argument("--image-version", default="1.3.0")
    p.add_argument("--approve-after", type=int, default=0, metavar="N")
    p.add_argument("--retry-after", type=int, default=1, metavar="SECONDS")
    p.add_argument("--fault", type=parse_fault, action="append", default=[], metavar="KIND@N")
    p.add_argument("--impostor", choices=make_creds.IMPOSTORS, help="be someone else's server, which a device must refuse; over https")
    a = p.parse_args()
    if a.impostor and a.mode != "https":
        p.error("--impostor needs https")
    server = Server(a.state, a.chunk_max, a.image.read_bytes() if a.image else None, a.image_ref, a.data_delay,
                    image_version=a.image_version, creds=a.creds, approve_after=a.approve_after, retry_after=a.retry_after, faults=a.fault)
    if a.mode == "mqtt":
        serve_mqtt(server, a.port)
        return
    context = None
    if a.mode == "https":
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.minimum_version = context.maximum_version = ssl.TLSVersion.TLSv1_2
        certificate = make_creds.make_impostor(a.creds, a.impostor) if a.impostor else a.creds / "server"
        context.load_cert_chain(f"{certificate}.pem", f"{certificate}.key")
        context.load_verify_locations(a.creds / "ca.pem")
        context.verify_mode = ssl.CERT_REQUIRED

        # Records the name each client sends at the start of TLS (SNI), or None, which a proxy routing by name needs.
        def sni(_sock, name, _context):
            with server.lock:
                if name not in server.stats["sni"]:
                    server.stats["sni"].append(name)
                    server.save()
        context.sni_callback = sni
    serve_http(server, a.listen, a.port, context)


if __name__ == "__main__":
    main()
