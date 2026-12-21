# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""Crashes Tracegale on an emulated Xtensa ESP32 chip and checks the crash is kept and decodes.

Runs inside a container that has Espressif's QEMU at /q and the build at /b (see xtensa-crash-check.sh): boots the image,
runs `tracegale test crash` at the shell, waits for the restart, checks the device says a crash is waiting, then reads
Tracegale's crash store out of RAM through QEMU's monitor and checks it the way the firmware does. Writes the dump to
/b/crash.dump for the decoder.

Usage: xtensa_crash_check.py <qemu machine> <store address, hex> <store size, hex> <build ID, hex>
"""
import os
import re
import select
import socket
import struct
import subprocess
import sys
import time
import zlib

STORE_MAGIC = 0x54474352
BUILD_ID_MAX = 32  # TG_BUILD_ID_MAX in firmware/src/build_id.h

machine, address, size, build_id = sys.argv[1], int(sys.argv[2], 16), int(sys.argv[3], 16), sys.argv[4]
qemu = subprocess.Popen(
    ["/q/qemu/bin/qemu-system-xtensa", "-nographic", "-M", machine, "-drive", "file=/b/flash.bin,if=mtd,format=raw",
     "-serial", "stdio", "-monitor", "unix:/tmp/monitor,server,nowait"],
    stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
console = b""


def fail(why):
    qemu.kill()
    sys.exit(f"{machine}: {why}\n--- console ---\n" + console[-3000:].decode(errors="replace"))


def expect(pattern, timeout):
    global console
    start, end = len(console), time.time() + timeout
    while time.time() < end:
        ready, _, _ = select.select([qemu.stdout], [], [], 0.5)
        if ready:
            console += os.read(qemu.stdout.fileno(), 4096)
            found = re.search(pattern, console[start:])
            if found:
                return found
    fail(f"waited {timeout} s for {pattern!r}")


def send(line):
    # QEMU's UART drops input straight after a reset, so wait, then send a blank line first.
    time.sleep(1)
    qemu.stdin.write(b"\n" + line.encode() + b"\n")
    qemu.stdin.flush()


expect(rb"uart:~\$", 60)
send("tracegale test crash")
expect(rb"ZEPHYR FATAL ERROR", 30)
expect(rb"uart:~\$", 60)
send("tracegale status")
waiting = expect(rb"crash waiting: (\d+) bytes", 15)
if int(waiting.group(1)) == 0:
    fail("no crash waiting after the restart")

monitor = socket.socket(socket.AF_UNIX)
monitor.connect("/tmp/monitor")
time.sleep(0.5)
monitor.recv(65536)
monitor.sendall(f'pmemsave 0x{address:x} {size} "/tmp/store.bin"\n'.encode())
for _ in range(20):
    time.sleep(0.5)
    if os.path.exists("/tmp/store.bin") and os.path.getsize("/tmp/store.bin") == size:
        break
qemu.kill()

store = open("/tmp/store.bin", "rb").read()
magic, crc, length, _, id_len = struct.unpack_from("<IIIBB", store)
data = 16 + BUILD_ID_MAX
if magic != STORE_MAGIC or length > len(store) - data:
    fail("the crash store isn't valid")
if zlib.crc32(store[data:data + length], zlib.crc32(store[8:data])) != crc:
    fail("the crash store's CRC is wrong")
if store[16:16 + id_len].hex() != build_id:
    fail(f"the crash's build ID {store[16:16 + id_len].hex()} isn't the image's {build_id}")
open("/b/crash.dump", "wb").write(store[data:data + length])
print(f"{machine}: a {length}-byte crash was kept through the restart, with the image's build ID")
