#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""A cellular modem that's only a program, for an emulated board whose firmware drives it with Zephyr's own cellular driver.

It's on the board's second serial port, and does what such a modem does there: it answers AT commands, shares the port between several
channels (3GPP TS 27.010, "CMUX"), registers with a network after a while, and once dialled, carries IP over PPP (RFC 1661, 1662 and
1332). The packets go through a cable.Cable, so the mobile network behind it can be as bad as wanted, and on to this machine.

And it misbehaves as modems do: no signal, a registration that's lost, a call that drops, and a modem that hangs until it's switched
off and on.

Written from those specifications and from what Zephyr's driver sends. It knows the commands that driver uses for a Quectel BG95, and
says OK to any other.
"""
import re
import select
import socket
import struct
import threading
import time

ROUTER_MAC, OUR_MAC = bytes.fromhex("52550a000202"), bytes.fromhex("525400123456")
OUR_IP, ROUTER_IP, DNS_IP = bytes([10, 0, 2, 15]), bytes([10, 0, 2, 2]), bytes([10, 0, 2, 3])

# Frame types of 27.010, without the poll/final bit.
SABM, UA, DM, DISC, UIH, UI = 0x2F, 0x63, 0x0F, 0x43, 0xEF, 0x03
PF = 0x10
LCP, IPCP, IP = 0xC021, 0x8021, 0x0021
CONF_REQ, CONF_ACK, CONF_NAK, CONF_REJ, TERM_REQ, TERM_ACK, CODE_REJ, PROTO_REJ, ECHO_REQ, ECHO_REPLY = range(1, 11)


def _crc8_table():
    table = []
    for i in range(256):
        for _ in range(8):
            i = (i >> 1) ^ (0xE0 if i & 1 else 0)
        table.append(i)
    return table


def _crc16_table():
    table = []
    for i in range(256):
        for _ in range(8):
            i = (i >> 1) ^ (0x8408 if i & 1 else 0)
        table.append(i)
    return table


CRC8, CRC16 = _crc8_table(), _crc16_table()


def fcs8(data):
    fcs = 0xFF
    for b in data:
        fcs = CRC8[fcs ^ b]
    return 0xFF - fcs


def fcs16(data):
    fcs = 0xFFFF
    for b in data:
        fcs = (fcs >> 8) ^ CRC16[(fcs ^ b) & 0xFF]
    return fcs ^ 0xFFFF


class Ppp:
    """The network's side of a PPP link. send() takes bytes for the serial side, and to_network() whole IP packets."""

    # RFC 1661's restart timer: a request that nobody answered is sent again.
    AGAIN_S = 3.0

    def __init__(self, send, to_network):
        self.send, self.to_network = send, to_network
        self.buffer, self.escaped, self.ident = bytearray(), False, 0
        self.over = False
        self._begin()

    def _begin(self):
        # Which side's options were agreed to, for each protocol, and what we asked for last.
        self.agreed = {LCP: set(), IPCP: set()}
        self.asked = {}
        self._ask(LCP, b"")

    @property
    def up(self):
        return len(self.agreed[LCP]) == 2 and len(self.agreed[IPCP]) == 2 and not self.over

    def tick(self):
        for protocol, (at, _, options) in list(self.asked.items()):
            if time.monotonic() - at >= self.AGAIN_S:
                self._ask(protocol, options)

    def _ask(self, protocol, options):
        self.ident = self.ident % 255 + 1
        self.asked[protocol] = (time.monotonic(), self.ident, options)
        self._packet(protocol, struct.pack(">BBH", CONF_REQ, self.ident, 4 + len(options)) + options)

    def _packet(self, protocol, body):
        frame = b"\xff\x03" + struct.pack(">H", protocol) + body
        frame += struct.pack("<H", fcs16(frame))
        out = bytearray(b"\x7e")
        for b in frame:
            if b < 0x20 or b in (0x7D, 0x7E):
                out += bytes([0x7D, b ^ 0x20])
            else:
                out.append(b)
        self.send(bytes(out) + b"\x7e")

    def from_network(self, packet):
        if self.up:
            self._packet(IP, packet)

    def receive(self, data):
        for b in data:
            if b == 0x7E:
                if len(self.buffer) >= 6 and fcs16(self.buffer[:-2]) == struct.unpack("<H", self.buffer[-2:])[0]:
                    self._frame(bytes(self.buffer[:-2]))
                self.buffer.clear()
                self.escaped = False
            elif b == 0x7D:
                self.escaped = True
            else:
                self.buffer.append(b ^ 0x20 if self.escaped else b)
                self.escaped = False

    def _frame(self, frame):
        if frame[:2] == b"\xff\x03":
            frame = frame[2:]
        # The protocol's number can be one byte, if that was agreed on.
        protocol, body = (frame[0], frame[1:]) if frame[0] & 1 else (struct.unpack(">H", frame[:2])[0], frame[2:])
        if protocol == IP:
            if self.up:
                self.to_network(body)
            return
        if protocol not in (LCP, IPCP):
            self.ident = self.ident % 255 + 1
            rejected = struct.pack(">H", protocol) + body
            self._packet(LCP, struct.pack(">BBH", PROTO_REJ, self.ident, 4 + len(rejected)) + rejected)
            return
        code, ident, length = struct.unpack(">BBH", body[:4])
        options = body[4:length]
        if code == CONF_REQ:
            if len(self.agreed[protocol]) == 2:
                # The board begins again, so everything is open once more.
                self._begin()
            self._answer(protocol, ident, options)
        elif code == CONF_ACK and protocol in self.asked and ident == self.asked[protocol][1]:
            del self.asked[protocol]
            self._agree(protocol, "ours")
        elif code == TERM_REQ:
            self._packet(protocol, struct.pack(">BBH", TERM_ACK, ident, 4))
            self.over = self.over or protocol == LCP
        elif code == ECHO_REQ and protocol == LCP:
            self._packet(LCP, struct.pack(">BBH", ECHO_REPLY, ident, length) + bytes(4) + options[4:])

    def _agree(self, protocol, side):
        self.agreed[protocol].add(side)
        if protocol == LCP and len(self.agreed[LCP]) == 2 and IPCP not in self.asked and "ours" not in self.agreed[IPCP]:
            self._ask(IPCP, bytes([3, 6]) + ROUTER_IP)

    def _answer(self, protocol, ident, options):
        """Agrees to what the board asks for, but gives it its addresses."""
        wrong, rest = b"", options
        while len(rest) >= 2 and rest[1] >= 2:
            kind, value, rest = rest[0], rest[2:rest[1]], rest[rest[1]:]
            if protocol == IPCP:
                right = {3: OUR_IP, 129: DNS_IP, 131: DNS_IP}.get(kind)
                if right is not None and value != right:
                    wrong += bytes([kind, 6]) + right
        code, answer = (CONF_NAK, wrong) if wrong else (CONF_ACK, options)
        self._packet(protocol, struct.pack(">BBH", code, ident, 4 + len(answer)) + answer)
        if code == CONF_ACK:
            self._agree(protocol, "theirs")


class Pace:
    """How many bytes a serial port has had the time for: 10 bits for each, and never a burst that a real one couldn't make."""

    def __init__(self, baud):
        self.per_s, self.at, self.left = baud / 10, time.monotonic(), 0.0

    def allowed(self):
        now = time.monotonic()
        self.left = min(self.left + (now - self.at) * self.per_s, 96)
        self.at = now
        return int(self.left)

    def used(self, count):
        self.left -= count


class Modem:
    """register_s is how long it takes to find a network after it's switched on. cable carries the packets."""

    def __init__(self, cable, register_s=3.0, baud=115200):
        self.cable, self.register_s = cable, register_s
        # What waits for the serial port: whole frames with their channel, and the rest of the one that's being sent.
        self.waiting, self.out, self.sends, self.takes = [], bytearray(), Pace(baud), Pace(baud)
        self.listener = socket.create_server(("127.0.0.1", 0))
        self.port = self.listener.getsockname()[1]
        # It takes the board's place at the cable.
        self.network = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.network.bind(("127.0.0.1", cable.ports[2]))
        self.serial = None
        self.counts = {"switched on": 0, "registered": 0, "calls": 0, "packets": 0, "told to wait": 0}
        self.lock = threading.RLock()
        self.hung_until = self.away_until = self.heard = 0.0
        self.running = True
        self._switch_on()
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()

    def serial_args(self):
        """What the board's emulator is started with, after the -serial of its console."""
        return ["-serial", f"tcp:127.0.0.1:{self.port}"]

    # --- what a test does to it

    def no_signal(self, seconds):
        """Its registration is gone for a while, and with it the call."""
        with self.lock:
            self.away_until = time.monotonic() + seconds
            self._unregister()

    def drop_call(self):
        """The network ends the call, and nothing else."""
        with self.lock:
            self._hang_up()

    def hang(self, seconds):
        """It answers nothing at all. After that long, switching it off and on has brought it back, as if new."""
        with self.lock:
            self.hung_until = time.monotonic() + seconds
            self._switch_on()

    # --- its state

    def _switch_on(self):
        self.counts["switched on"] += 1
        self.mux, self.frame, self.lines, self.stopped = False, bytearray(), {}, set()
        self.reports, self.registered, self.radio_on, self.ppp, self.dialled = None, False, None, None, None

    def _unregister(self):
        was, self.registered = self.registered, False
        self._hang_up()
        if was and self.reports is not None:
            self._line(self.reports, "+CEREG: 2")

    def _connect(self, channel):
        self.counts["calls"] += 1
        self._line(channel, "CONNECT")
        self.dialled, self.ppp_channel = None, channel
        self.ppp = Ppp(lambda data: self._send(channel, data), self._to_network)

    def _hang_up(self):
        if self.ppp:
            channel, self.ppp = self.ppp_channel, None
            self._line(channel, "NO CARRIER")

    # --- the serial port

    def _run(self):
        self.listener.settimeout(0.2)
        while self.running:
            if self.serial is None:
                try:
                    self.serial, _ = self.listener.accept()
                except (TimeoutError, OSError):
                    continue
            # The serial port is looked at when there was the time for some bytes. What's too early waits in the socket.
            room = self.takes.allowed()
            ready, _, _ = select.select([self.network, *([self.serial] if room >= 16 else [])], [], [], 0.002 if self.out or self.waiting or room < 16 else 0.02)
            with self.lock:
                self._tick()
                self._drain()
                for source in ready:
                    try:
                        data = source.recv(65536 if source is self.network else room)
                    except OSError:
                        data = b""
                    if source is self.serial:
                        self.takes.used(len(data))
                    if source is self.network:
                        self._from_network(data)
                    elif not data:
                        # The board's emulator is gone. Another may come.
                        self.serial.close()
                        self.serial = None
                    elif time.monotonic() >= self.hung_until:
                        self._from_board(data)

    def _tick(self):
        now = time.monotonic()
        if now < self.hung_until:
            return
        if self.ppp:
            self.ppp.tick()
        if self.radio_on is not None and not self.registered and now >= max(self.radio_on + self.register_s, self.away_until):
            self.registered = True
            self.counts["registered"] += 1
            if self.reports is not None:
                self._line(self.reports, "+CEREG: 1")
            if self.dialled is not None:
                self._connect(self.dialled)

    def _write(self, channel, data):
        self.waiting.append((channel, data))

    def _drain(self):
        if not self.serial or time.monotonic() < self.hung_until:
            self.waiting.clear()
            self.out.clear()
            return
        if len(self.out) < 32:
            # The next frame, unless the board asked for silence on its channel.
            i = next((i for i, (channel, _) in enumerate(self.waiting) if channel not in self.stopped), None)
            if i is not None:
                self.out += self.waiting.pop(i)[1]
        data = self.out[:self.sends.allowed()]
        if data:
            del self.out[:len(data)]
            self.sends.used(len(data))
            try:
                self.serial.sendall(data)
            except OSError:
                pass

    def _send(self, channel, data):
        """Bytes on a channel: as they are, or in frames once the port is shared. Channel 0 is the port itself before that."""
        if not self.mux:
            self._write(0, data)
            return
        for i in range(0, len(data), 120):
            self._send_frame(channel, UIH, data[i:i + 120], command=False)

    def _send_frame(self, channel, kind, data=b"", command=False):
        head = bytes([(channel << 2) | (0x02 if command else 0) | 1, kind, (len(data) << 1) | 1])
        self._write(channel, b"\xf9" + head + data + bytes([fcs8(head)]) + b"\xf9")

    def _line(self, channel, text):
        self._send(channel, f"\r\n{text}\r\n".encode())

    def _from_board(self, data):
        if not self.mux:
            self._commands(0, data)
            return
        quiet, self.heard = time.monotonic() - self.heard, time.monotonic()
        if data.startswith(b"AT") and (quiet > 1 or not self.frame):
            # Commands, although it shares its port: the board started again, maybe in the middle of a frame, and has switched the modem
            # off and on for that. There's a wire for it on a real board, which this modem doesn't have.
            self._switch_on()
            self._commands(0, data)
            return
        self.frame += data
        while True:
            # Flags stand before and after each frame, and any number between two.
            while self.frame and self.frame[0] == 0xF9:
                del self.frame[0]
            if len(self.frame) < 4:
                return
            size, head = self.frame[2] >> 1, 3
            if not self.frame[2] & 1:
                size, head = size | (self.frame[3] << 7), 4
            if len(self.frame) < head + size + 1:
                return
            address, kind, body = self.frame[0], self.frame[1], bytes(self.frame[head:head + size])
            whole = fcs8(self.frame[:head]) == self.frame[head + size]
            del self.frame[:head + size + 1]
            if whole:
                self._framed(address >> 2, kind & ~PF, body)
                if not self.mux:
                    return

    def _framed(self, channel, kind, body):
        if kind == SABM:
            self.lines[channel] = b""
            self._send_frame(channel, UA | PF, command=True)
        elif kind == DISC:
            if self.ppp and channel == self.ppp_channel:
                self.ppp = None
            self._send_frame(channel, UA | PF, command=True)
            if channel == 0:
                self.mux = False
        elif kind in (UIH, UI) and channel == 0:
            self._control(body)
        elif kind in (UIH, UI):
            if self.ppp and channel == self.ppp_channel:
                self.ppp.receive(body)
                if self.ppp and self.ppp.over:
                    self._hang_up()
            else:
                self._commands(channel, body)

    def _control(self, body):
        """The multiplexer's own messages. A command is answered with the same, marked as a response."""
        if len(body) < 2 or not body[0] & 0x02:
            return
        self._send_frame(0, UIH, bytes([body[0] & ~0x02]) + body[1:], command=False)
        if body[0] >> 2 == 0x38 and len(body) >= 4:
            # A channel's signals. With flow control on, the board can't take more on it for now.
            if body[3] & 0x02:
                self.stopped.add(body[2] >> 2)
                self.counts["told to wait"] += 1
            else:
                self.stopped.discard(body[2] >> 2)
        elif body[0] >> 2 == 0x30:
            # Close down: back to one channel, and AT commands.
            self.mux, self.ppp, self.reports = False, None, None

    # --- AT commands

    def _commands(self, channel, data):
        self.lines[channel] = self.lines.get(channel, b"") + data
        while b"\r" in self.lines.get(channel, b""):
            line, self.lines[channel] = self.lines[channel].split(b"\r", 1)
            command = line.strip().decode(errors="replace")
            if command:
                self._command(channel, command)
                if self.ppp and channel == self.ppp_channel:
                    rest, self.lines[channel] = self.lines[channel], b""
                    self.ppp.receive(rest)
                    return

    def _command(self, channel, command):
        upper = command.upper()
        answers = {"AT+CGSN": "356938035643809", "AT+CGMM": "BG95-M3", "AT+CGMI": "Quectel", "AT+QGMR": "BG95M3LAR02A04", "AT+CGMR": "BG95M3LAR02A04",
                   "AT+CIMI": "001010123456789", "AT+QCCID": "+QCCID: 89860000000000000001",
                   "AT+CSQ": "+CSQ: 21,99" if self.registered else "+CSQ: 99,99",
                   "AT+CEREG?": f"+CEREG: 1,{1 if self.registered else 2}"}
        if upper in answers:
            self._line(channel, answers[upper])
        if channel == self.dialled:
            # A command ends a call that still waits for a network.
            self.dialled = None
        if upper.startswith("ATD"):
            if self.registered:
                self._connect(channel)
            else:
                self.dialled = channel
            return
        if upper == "AT+QPOWD=1":
            self._line(channel, "OK")
            self._line(channel, "POWERED DOWN")
            self._switch_on()
            return
        if upper.startswith("AT+CFUN="):
            if not upper.endswith("=1"):
                self.radio_on = None
                self._unregister()
            elif self.radio_on is None:
                self.radio_on = time.monotonic()
        if re.fullmatch(r"AT\+CEREG=[12]", upper):
            self.reports = channel
        elif upper == "AT+CEREG=0":
            self.reports = None
        self._line(channel, "OK")
        if upper.startswith("AT+CMUX="):
            self.mux, self.frame, self.lines = True, bytearray(), {}

    # --- packets, which the router behind the cable wants in Ethernet frames

    def _to_network(self, packet):
        self.counts["packets"] += 1
        self.network.sendto(ROUTER_MAC + OUR_MAC + b"\x08\x00" + packet, ("127.0.0.1", self.cable.ports[0]))

    def _from_network(self, frame):
        if frame[12:14] == b"\x08\x06" and frame[20:22] == b"\x00\x01" and frame[38:42] == OUR_IP:
            # The router asks who has the board's address.
            answer = frame[6:12] + OUR_MAC + frame[12:20] + b"\x00\x02" + OUR_MAC + OUR_IP + frame[22:32]
            self.network.sendto(answer, ("127.0.0.1", self.cable.ports[0]))
        elif frame[12:14] == b"\x08\x00" and self.ppp and self.registered:
            self.counts["packets"] += 1
            # Ethernet pads short frames, so the packet's own length counts.
            self.ppp.from_network(frame[14:14 + struct.unpack(">H", frame[16:18])[0]])

    def close(self):
        self.running = False
        self.thread.join(2)
        for s in (self.serial, self.listener, self.network):
            if s:
                s.close()
