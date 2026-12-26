#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""A network between an emulated board and this machine that's as bad as the ones in the field. For tests that emulate a board with
QEMU, such as server/test/bad_networks.py.

The board's QEMU hands over each Ethernet frame, and Cable loses, delays, reorders, repeats, damages or holds them up, on their way to
a second QEMU without a machine in it, whose built-in router takes them to this machine, which the board sees as 10.0.2.2. So it's Zephyr's
own TCP that has to cope, not this machine's. It needs no root, and changes nothing outside the test.
"""
import heapq
import random
import select
import shutil
import socket
import subprocess
import threading
import time


class Cable:
    """Times are in seconds, shares from 0 to 1, and rate in bits a second, each way; 0 is no limit. router has more settings for QEMU's built-in
    router, such as "ipv4=off"."""

    def __init__(self, delay=0.0, jitter=0.0, loss=0.0, reorder=0.0, repeat=0.0, damage=0.0, rate=0, queue=2.0, seed=1, router=""):
        self.delay, self.jitter, self.loss, self.reorder, self.repeat, self.damage = delay, jitter, loss, reorder, repeat, damage
        self.rate, self.queue = rate, queue
        self.random = random.Random(seed)
        self.counts = {"frames": 0, "lost": 0, "queue full": 0, "reordered": 0, "repeated": 0, "damaged": 0, "cut": 0, "bytes": 0, "ip bytes": 0}
        self.cut_until = 0.0
        self.sockets, self.ports = [], []
        for _ in range(4):
            s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            s.bind(("127.0.0.1", 0))
            self.sockets.append(s)
            self.ports.append(s.getsockname()[1])
        # Two are this cable's ends. The other two only reserve a port, which the emulators then take.
        self.board, self.router_end = self.sockets[0], self.sockets[1]
        self.sockets[2].close()
        self.sockets[3].close()
        self.qemu = shutil.which("qemu-system-arm")
        self.router, self.router_settings = None, "," + router if router else ""
        self._start_router()
        self.running = True
        self.thread = threading.Thread(target=self._carry, daemon=True)
        self.thread.start()

    def netdev(self, name="n0"):
        """What the board's emulator is started with, before its -net nic,netdev=<name>."""
        return ["-netdev", self._dgram(name, self.ports[2], self.ports[0])]

    @staticmethod
    def _dgram(name, local, remote):
        return (f"dgram,id={name},local.type=inet,local.host=127.0.0.1,local.port={local},"
                f"remote.type=inet,remote.host=127.0.0.1,remote.port={remote}")

    def _start_router(self):
        self.router = subprocess.Popen([self.qemu, "-machine", "none", "-nodefaults", "-display", "none", "-monitor", "none", "-serial", "none",
                                        "-netdev", self._dgram("d0", self.ports[3], self.ports[1]), "-netdev", "user,id=u0" + self.router_settings,
                                        "-netdev", "hubport,id=h0,hubid=0,netdev=d0", "-netdev", "hubport,id=h1,hubid=0,netdev=u0"],
                                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

    def cut(self, seconds):
        """Nothing gets through for a while, either way."""
        self.cut_until = time.monotonic() + seconds

    def new_router(self):
        """Forgets every connection, as when a mobile network gives the device another address."""
        self.router.kill()
        self.router.wait()
        self._start_router()

    def _carry(self):
        waiting, number = [], 0
        # When each direction is free again, and when its last frame arrives, since a link keeps the order unless told otherwise.
        free, last = [0.0, 0.0], [0.0, 0.0]
        targets = [(self.router_end, ("127.0.0.1", self.ports[3])), (self.board, ("127.0.0.1", self.ports[2]))]
        while self.running:
            now = time.monotonic()
            while waiting and waiting[0][0] <= now:
                _, _, way, frame = heapq.heappop(waiting)
                try:
                    targets[way][0].sendto(frame, targets[way][1])
                except OSError:
                    pass
            ready, _, _ = select.select([self.board, self.router_end], [], [], min(0.2, max(0.0, waiting[0][0] - now)) if waiting else 0.2)
            now = time.monotonic()
            for s in ready:
                way = 0 if s is self.board else 1
                try:
                    frame = s.recv(65536)
                except OSError:
                    continue
                self.counts["frames"] += 1
                self.counts["bytes"] += len(frame)
                # What a mobile operator counts: the IP packet's own length, without Ethernet's header and padding.
                if frame[12:14] == b"\x08\x00":
                    self.counts["ip bytes"] += int.from_bytes(frame[16:18], "big")
                elif frame[12:14] == b"\x86\xdd":
                    self.counts["ip bytes"] += 40 + int.from_bytes(frame[18:20], "big")
                if now < self.cut_until:
                    self.counts["cut"] += 1
                    continue
                if self.random.random() < self.loss:
                    self.counts["lost"] += 1
                    continue
                at = now
                if self.rate:
                    if free[way] - now > self.queue:
                        self.counts["queue full"] += 1
                        continue
                    free[way] = at = max(now, free[way]) + len(frame) * 8 / self.rate
                at += max(0.0, self.delay + self.random.uniform(-self.jitter, self.jitter))
                if self.random.random() < self.reorder:
                    self.counts["reordered"] += 1
                    at += self.delay + 0.02
                else:
                    at = last[way] = max(at, last[way])
                if self.random.random() < self.damage and len(frame) > 34:
                    self.counts["damaged"] += 1
                    where = self.random.randrange(34, len(frame))
                    frame = frame[:where] + bytes([frame[where] ^ (1 << self.random.randrange(8))]) + frame[where + 1:]
                twice = self.random.random() < self.repeat
                self.counts["repeated"] += twice
                for _ in range(1 + twice):
                    number += 1
                    heapq.heappush(waiting, (at, number, way, frame))

    def close(self):
        self.running = False
        self.thread.join(2)
        self.router.kill()
        self.router.wait()
        self.board.close()
        self.router_end.close()
