#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""End-to-end test: a simulated device, provisioned at runtime through its shell, against a real TLS server.

It creates throwaway credentials, which are never stored in the repository.
Usage: run_e2e.py <zephyr.exe of samples/connect, built for native_sim> [--connect-blocking]
       run_e2e.py --qemu <zephyr.elf of samples/connect, built for qemu_cortex_m3 with overlay-qemu.conf,
                          or for qemu_riscv32 with overlay-qemu-riscv.conf>

--connect-blocking says that it was built with CONFIG_TRACEGALE_CONNECT_BLOCKING=y.

The second form runs on Zephyr's own TCP stack: on Arm with 64 KB of RAM, and on RISC-V with Tracegale's default stack. The
machine is chosen from the ELF file. It also crashes the device on purpose and checks that the crash arrives after the
restart. These targets have no flash, so the device is provisioned again after restarting.
"""
import base64
import collections
import json
import random
import re
import select
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
SERVER = ROOT / "tools" / "wire" / "spec_server.py"
# Shell lines are limited to 256 characters by default, and anything longer is cut off, so pieces stay well below that.
CHUNK = 120


def openssl(*args):
    subprocess.run(["openssl", *args], check=True, capture_output=True)


def issue(folder, name, common_name, ca):
    key, csr, pem, ext = (folder / f"{name}.{kind}" for kind in ("key", "csr", "pem", "ext"))
    openssl("ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", str(key))
    openssl("req", "-new", "-key", str(key), "-subj", f"/CN={common_name}", "-out", str(csr))
    ext.write_text(f"subjectAltName=DNS:{common_name}\n")
    openssl("x509", "-req", "-in", str(csr), "-CA", str(folder / f"{ca}.pem"), "-CAkey", str(folder / f"{ca}.key"), "-CAcreateserial",
            "-days", "2", "-sha256", "-extfile", str(ext), "-out", str(pem))


def new_ca(folder, name):
    key = folder / f"{name}.key"
    openssl("ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", str(key))
    openssl("req", "-x509", "-new", "-key", str(key), "-subj", f"/CN={name}", "-days", "2", "-sha256", "-out", str(folder / f"{name}.pem"))


def der(folder, name, kind):
    out = folder / f"{name}.der"
    if kind == "cert":
        openssl("x509", "-in", str(folder / f"{name}.pem"), "-outform", "DER", "-out", str(out))
    else:
        openssl("pkcs8", "-topk8", "-nocrypt", "-in", str(folder / f"{name}.key"), "-outform", "DER", "-out", str(out))
    return out.read_bytes()


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class Device:
    def __init__(self, exe, flash, extra=()):
        self.proc = subprocess.Popen([exe, f"--flash={flash}", *extra], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, bufsize=0)
        self.output = ""
        self.expect("uart:~$", 20)

    def pump(self, seconds):
        ready, _, _ = select.select([self.proc.stdout], [], [], seconds)
        if ready:
            data = self.proc.stdout.read1(4096) if hasattr(self.proc.stdout, "read1") else self.proc.stdout.read(4096)
            self.output += data.decode(errors="replace")

    def expect(self, text, seconds=10):
        end = time.time() + seconds
        while time.time() < end:
            if text in self.output:
                return
            self.pump(0.1)
        raise AssertionError(f"never saw {text!r}. Output ended with:\n{self.output[-1500:]}")

    def command(self, line, expect=None):
        self.output = ""
        for start in range(0, len(line), 32):
            self.proc.stdin.write(line[start:start + 32].encode())
            time.sleep(0.01)
        self.proc.stdin.write(b"\n")
        self.expect(expect or "uart:~$")
        self.pump(0.2)
        return self.output

    def status(self):
        self.command("tracegale status", "build id:")
        # The last line may still be arriving.
        end = time.time() + 5
        while "\n" not in self.output.split("build id:")[-1] and time.time() < end:
            self.pump(0.1)
        out = self.output
        fields = {}
        for line in out.replace("\r", "\n").split("\n"):
            if ": " in line:
                key, value = line.split(": ", 1)
                fields[key.split("uart:~$")[-1].strip()] = value.strip()
        return fields

    def wait_status(self, check, seconds=20, kick=False):
        end = time.time() + seconds
        last = {}
        while time.time() < end:
            last = self.status()
            if check(last):
                return last
            if kick:
                self.command("tracegale connect")
            time.sleep(0.5)
        raise AssertionError(f"status never reached the expected state: {last}")

    def stop(self):
        self.proc.kill()
        self.proc.wait()


class RudeProxy:
    """Stands before a TLS server, and passes everything on. Asked to, it hangs up on the device just before the server's nth message of
    a connection reaches it, without the goodbye that TLS has: as when a proxy or a router between them restarts."""

    def __init__(self, target):
        self.target, self.at, self.hung_up = target, 0, 0
        self.listener = socket.create_server(("127.0.0.1", 0))
        self.port = self.listener.getsockname()[1]
        threading.Thread(target=self._accept, daemon=True).start()

    def _accept(self):
        while True:
            try:
                device, _ = self.listener.accept()
                server = socket.create_connection(("127.0.0.1", self.target))
            except OSError:
                return
            threading.Thread(target=self._pass, args=(device, server), daemon=True).start()
            threading.Thread(target=self._pass_records, args=(server, device), daemon=True).start()

    @staticmethod
    def _pass(source, sink):
        try:
            while data := source.recv(65536):
                sink.sendall(data)
        except OSError:
            pass
        RudeProxy._close(sink)

    def _pass_records(self, server, device):
        messages, held = 0, b""
        try:
            while data := server.recv(65536):
                held += data
                while len(held) >= 5 and len(held) >= 5 + int.from_bytes(held[3:5], "big"):
                    size = 5 + int.from_bytes(held[3:5], "big")
                    # 23 is application data: a message, rather than a part of the handshake.
                    messages += held[0] == 23
                    if held[0] == 23 and messages == self.at:
                        self.at = 0
                        self.hung_up += 1
                        held = b""
                        break
                    device.sendall(held[:size])
                    held = held[size:]
                else:
                    continue
                break
        except OSError:
            pass
        self._close(device)
        self._close(server)

    @staticmethod
    def _close(sock):
        try:
            # What was sent still arrives, and then the end of the connection.
            sock.shutdown(socket.SHUT_WR)
        except OSError:
            pass

    def close(self):
        self.listener.close()


def check_hang_ups(device, proxy, messages, seconds=60):
    """The device goes on, and gets through again, wherever the other end hung up."""
    for n in messages:
        before, was = proxy.hung_up, int(device.status()["successes"])
        proxy.at = n
        end = time.time() + seconds
        while proxy.hung_up == before:
            assert time.time() < end, f"the connection never got as far as message {n}"
            device.command("tracegale connect")
            time.sleep(0.5)
        # A device that waits for what will never come, without giving its other threads a turn, doesn't answer either.
        device.wait_status(lambda s: int(s["successes"]) > was, seconds, kick=True)


def check_link(device, seconds=60):
    """The firmware's own check of its connection, step by step, against the server that's running."""
    device.command("tracegale test link", "trying the connection")
    device.expect("connection: 0 wrong", seconds)
    for part in ("a check-in took", "every byte value passes", "arrives whole", "connections in a row work", "a server that isn't from the device's CA is refused"):
        assert part in device.output, (part, device.output[-3000:])


def damage(data, dice):
    """Changes a device's flash as a fault may, somewhere among what's stored: a bit turned over, some bytes that mean nothing, a piece
    that was never written, or a hundred single bits."""
    used = [at for at, byte in enumerate(data) if byte != 0xff]
    at = dice.choice(used)
    kind = dice.randrange(4)
    if kind == 0:
        data[at] ^= 1 << dice.randrange(8)
    elif kind == 3:
        for at in dice.choices(used, k=100):
            data[at] ^= 1 << dice.randrange(8)
    else:
        size = dice.randrange(1, 300)
        data[at:at + size] = dice.randbytes(size) if kind == 1 else b"\xff" * size
    return ("one bit", "random bytes", "bytes missing", "100 bits")[kind]


def check_damage(exe, flash, port, creds, rounds, seed=1):
    """Whatever a fault leaves in its storage, a device starts, tries its server or waits to be provisioned, and can be provisioned again.
    One that crashed at every start would be lost for good."""
    dice = random.Random(seed)
    whole, damaged = Path(flash).read_bytes(), Path(flash).with_name("damaged.bin")
    ended = collections.Counter()
    for n in range(rounds):
        data = bytearray(whole)
        kind = damage(data, dice)
        damaged.write_bytes(data[:len(whole)])
        device = None
        try:
            device = Device(exe, damaged)
            status = device.wait_status(lambda s: s["state"] in ("unprovisioned", "idle", "backing off"), 60)
            ended[status["state"]] += 1
            if n % 4 == 0:
                device.command("tracegale erase", "erased")
                device.stop()
                device = Device(exe, damaged)
                assert device.status()["state"] == "unprovisioned"
                provision(device, port, creds)
                device.wait_status(lambda s: s["successes"] != "0", 60, kick=True)
        except AssertionError as error:
            raise AssertionError(f"round {n}, {kind}: {error}\n{device.output[-3000:] if device else ''}") from error
        finally:
            if device:
                device.stop()
    return dict(ended)


class Server:
    def __init__(self, folder, port, name, extra=()):
        self.state = folder / f"state-{name}-{port}.json"
        self.state.unlink(missing_ok=True)
        self.proc = subprocess.Popen([sys.executable, str(SERVER), "https", str(port), str(folder / name), str(self.state),
                                      *extra], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        # An impostor makes its certificates first, which takes a busy machine a while.
        for _ in range(300):
            with socket.socket() as s:
                if s.connect_ex(("127.0.0.1", port)) == 0:
                    return
            if self.proc.poll() is not None:
                break
            time.sleep(0.1)
        raise AssertionError("the test server didn't start")

    def stats(self):
        return json.loads(self.state.read_text())

    def stop(self):
        self.proc.terminate()
        self.proc.wait()


def enter(device, name, data):
    """Types a credential in pieces. The device reports its running total after each, so a piece that came in short shows at once: on a busy
    machine, an emulated serial port loses some of what's typed. @return False then, to enter it again from the start, as a person would."""
    for start in range(0, len(data), CHUNK):
        piece = base64.b64encode(data[start:start + CHUNK]).decode()
        total = min(start + CHUNK, len(data))
        try:
            output = device.command(f"tracegale cred {name} {piece}", f"{name}: ")
        except AssertionError:
            # Not even the end of the line came through. This ends it, whatever is on it.
            output = device.command("")
        end = time.time() + 5
        while not re.search(rf"{name}: \d+ bytes", output) and time.time() < end:
            device.pump(0.1)
            output = device.output
        assert piece[:16] not in output, f"the shell echoed a piece of the {name}"
        if f"{name}: {total} bytes" not in output:
            print(f"  the {name} came in short, so it's entered again")
            device.command(f"tracegale cred {name} clear", f"{name}: 0 bytes")
            return False
    return True


def provision(device, port, creds, host="localhost", expect="provisioned"):
    # As the web app's commands do: the shell then shows nothing of it, so the key stays out of the terminal's scroll-back.
    device.command("tracegale hide", "hidden until")
    # Each credential starts again, as in the web app's commands, so what a refused commit left behind doesn't count.
    for name in ("ca", "cert", "key"):
        device.command(f"tracegale cred {name} clear", f"{name}: 0 bytes")
    device.command(f"tracegale server {host} {port}")
    for name, data in creds.items():
        assert any(enter(device, name, data) for _ in range(3)), f"the {name} came in short three times: {device.output[-500:]}"
    return device.command("tracegale commit", expect)


def find_qemu(name):
    found = shutil.which(name)
    if found:
        return found
    # CI has QEMU only inside the Zephyr SDK.
    matches = sorted(Path.home().glob(f"zephyr-sdk-*/hosttools/sysroots/*/usr/bin/{name}"))
    if not matches:
        raise AssertionError(f"{name} wasn't found")
    return str(matches[-1])


def qemu_command(elf, folder):
    """The emulator for the ELF file's architecture, as Zephyr's boards qemu_cortex_m3 and qemu_riscv32 start it."""
    data = Path(elf).read_bytes()
    order = "<" if data[5] == 1 else ">"
    machine, = struct.unpack_from(order + "H", data, 18)
    if machine == 40:  # EM_ARM
        return [find_qemu("qemu-system-arm"), "-cpu", "cortex-m3", "-machine", "lm3s6965evb",
                "-netdev", "user,id=n0", "-net", "nic,netdev=n0", "-kernel", elf], "Arm Cortex-M3 with 64 KB of RAM"
    if machine == 243 and data[4] == 1:  # EM_RISCV, 32-bit
        # The CPU has the entropy source (zkr) that the board's random number driver reads.
        command = [find_qemu("qemu-system-riscv32"), "-machine", "virt", "-bios", "none", "-m", "256",
                   "-cpu", "rv32i,i=on,m=on,a=on,f=on,d=on,c=on,zicsr=on,zifencei=on,zkr=on,pmp=on,u=on",
                   "-global", "virtio-mmio.force-legacy=false",
                   "-netdev", "user,id=n0", "-device", "virtio-net-device,netdev=n0,bus=virtio-mmio-bus.0"]
        # This image runs from RAM. Given the ELF file, QEMU loads it again at every reset and clears the rest of each
        # segment, which includes the RAM that Zephyr leaves alone at boot, where the crash waits. A real chip's reset
        # doesn't do that. So only the bytes that are in the file are loaded, each part at its address.
        phoff, = struct.unpack_from(order + "I", data, 0x1C)
        size, count = struct.unpack_from(order + "HH", data, 0x2A)
        for i in range(count):
            kind, offset, _, address, in_file = struct.unpack_from(order + "IIIII", data, phoff + i * size)
            if kind == 1 and in_file > 0:  # PT_LOAD
                part = Path(folder) / f"image-{i}.bin"
                part.write_bytes(data[offset:offset + in_file])
                command += ["-device", f"loader,file={part},addr={address:#x},force-raw=on"]
        return command, "RISC-V"
    raise AssertionError(f"no emulator for ELF machine {machine}")


def elf_build_id(elf):
    """The GNU build ID that the firmware should report, read from its ELF file's notes."""
    data = Path(elf).read_bytes()
    order = "<" if data[5] == 1 else ">"
    if data[4] == 2:
        shoff, = struct.unpack_from(order + "Q", data, 0x28)
        size, count = struct.unpack_from(order + "HH", data, 0x3A)
    else:
        shoff, = struct.unpack_from(order + "I", data, 0x20)
        size, count = struct.unpack_from(order + "HH", data, 0x2E)
    for i in range(count):
        header = shoff + i * size
        kind, = struct.unpack_from(order + "I", data, header + 4)
        if kind != 7:  # SHT_NOTE
            continue
        offset, length = struct.unpack_from(order + ("QQ" if data[4] == 2 else "II"), data, header + (24 if data[4] == 2 else 16))
        notes = data[offset:offset + length]
        while len(notes) >= 12:
            name_size, desc_size, note_type = struct.unpack_from(order + "III", notes)
            name_end = 12 + (name_size + 3) // 4 * 4
            if note_type == 3 and notes[12:16] == b"GNU\0":
                return notes[name_end:name_end + desc_size].hex()
            notes = notes[name_end + (desc_size + 3) // 4 * 4:]
    raise AssertionError("the image has no build ID")


class QemuDevice(Device):
    def __init__(self, elf, folder):
        # A restart resets the emulated board, and keeps its RAM, as a real warm reset does.
        command, self.target = qemu_command(elf, folder)
        self.proc = subprocess.Popen(command + ["-nographic", "-serial", "stdio", "-monitor", "none"],
                                     stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, bufsize=0)
        self.output = ""
        self.expect("uart:~$", 30)
        # The emulated UART drops what arrives straight after it starts, as after a reset below: on v4.3 it lost the first
        # command (2026-12-24).
        time.sleep(1)
        self.command("")


def run_qemu(elf):
    with tempfile.TemporaryDirectory(prefix="tg-e2e-") as tmp:
        folder = Path(tmp)
        good = folder / "good"
        good.mkdir()
        new_ca(good, "ca")
        issue(good, "device", "tg-e2e-device", "ca")
        # QEMU's network reaches this machine at 10.0.2.2, so the certificate names that address. Mbed TLS checks it.
        key, csr, ext = good / "server.key", good / "server.csr", good / "server.ext"
        openssl("ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", str(key))
        openssl("req", "-new", "-key", str(key), "-subj", "/CN=tracegale-e2e", "-out", str(csr))
        ext.write_text("subjectAltName=IP:10.0.2.2\n")
        openssl("x509", "-req", "-in", str(csr), "-CA", str(good / "ca.pem"), "-CAkey", str(good / "ca.key"), "-CAcreateserial",
                "-days", "2", "-sha256", "-extfile", str(ext), "-out", str(good / "server.pem"))
        creds = {"ca": der(good, "ca", "cert"), "cert": der(good, "device", "cert"), "key": der(good, "device", "key")}
        port = free_port()
        server = Server(folder, port, "good")
        device = QemuDevice(elf, folder)
        try:
            provision(device, port, creds, host="10.0.2.2")
            status = device.wait_status(lambda s: s["successes"] != "0", 60, kick=True)
            stats = server.stats()
            assert stats["messages"] >= 1 and stats["malformed"] == 0, stats
            # Without Tracegale's thread, 0 means that this Zephyr can't measure the thread that's running.
            left = lambda s: f"{s['stack free']} bytes" if s["stack free"] != "0" or "longest step" not in s else "not known"
            print(f"PASS Zephyr's own TCP stack on {device.target} connects. Stack left: {left(status)}")
            build_id = elf_build_id(elf)
            assert status["build id"] == build_id, (status["build id"], build_id)
            assert server.stats()["hello_build_ids"] == [build_id], server.stats()
            print("PASS the device reports the build ID that its ELF file has")
            if "longest step" not in status:
                # Tracegale's own thread has the stack for it. In the other build, the shell's thread would need more than there is.
                check_link(device, 120)
                assert server.stats()["malformed"] == 0, server.stats()
                print(f"PASS its own check of the connection finds nothing wrong, with {device.status()['stack free']} bytes of stack left")

            assert status["crash waiting"] == "0 bytes", status
            # With logging in the build, the records waiting when it crashes are kept through the restart.
            # Log lines redraw the shell's prompt, so the command's own summary line is what's waited for.
            try:
                has_logs = "records waiting" in device.command("tracegale logs", "dropped")
            except AssertionError:
                has_logs = False
            device.output = ""
            device.proc.stdin.write(b"tracegale test fault\n")
            device.expect("crashing with an undefined instruction")
            if has_logs:
                # printk, the boot banner too, goes through the log then, and may not show before the shell's prompt.
                device.expect("restarting", 30)
                device.output = ""
            else:
                device.expect("Booting Zephyr", 30)
            device.expect("uart:~$", 30)
            # The emulated UART drops what arrives straight after a reset.
            time.sleep(1)
            device.command("")
            status = device.status()
            assert status["crash waiting"] != "0 bytes", status
            if has_logs:
                device.command("tracegale logs", "dropped")
                end = time.time() + 15
                while "FATAL ERROR" not in device.output and time.time() < end:
                    device.pump(0.5)
                kept = device.output
                assert "FATAL ERROR" in kept, kept
                print("PASS the log records from just before the crash are still waiting after the restart")
            provision(device, port, creds, host="10.0.2.2")
            status = device.wait_status(lambda s: s["crashes sent"] == "1", 60, kick=True)
            assert status["crash waiting"] == "0 bytes", status
            stats = server.stats()
            assert len(stats["completed"]) == 1 and stats["hash_failures"] == 0, stats
            crash = stats["completed"][0]
            dump = bytes.fromhex(crash["data"])
            assert crash["kind"] == 1 and dump[:2] == b"ZE", crash
            assert crash["build_id"] == build_id, crash
            print(f"PASS a crash survives the restart and arrives complete: {len(dump)} bytes, flags {crash['flags']}, "
                  f"with the build ID it crashed in. Stack left after sending it: {left(status)}")
            if "longest step" in status:
                # The application's own loop runs it. The emulator is no clock, so this only finds a call that waited.
                assert int(status["longest step"].split()[0]) < 100, status
                print(f"PASS the application's own loop was held up for {status['longest step']} at the most")
            if len(sys.argv) > 3:
                Path(sys.argv[3]).write_bytes(dump)
        finally:
            device.stop()
            server.stop()


def main():
    # run_e2e.py --qemu <elf> [file to save the crash in]
    if sys.argv[1] == "--qemu":
        run_qemu(sys.argv[2])
        return
    exe = sys.argv[1]
    passed = []
    with tempfile.TemporaryDirectory(prefix="tg-e2e-") as tmp:
        folder = Path(tmp)
        good = folder / "good"
        good.mkdir()
        new_ca(good, "ca")
        issue(good, "server", "localhost", "ca")
        issue(good, "device", "tg-e2e-device", "ca")
        creds = {"ca": der(good, "ca", "cert"), "cert": der(good, "device", "cert"), "key": der(good, "device", "key")}
        flash = folder / "flash.bin"
        port = free_port()

        device = Device(exe, flash)
        try:
            status = device.status()
            assert status["state"] == "unprovisioned", status
            assert status["attempts"] == "0", status
            passed.append("a new device waits to be provisioned, and doesn't connect")

            # One whole DER element, so Tracegale's own checks pass, which isn't a certificate: commit loads it with Mbed TLS,
            # as the connection would, and refuses it. A 512-byte Mbed TLS heap used to fail this way only when connecting.
            provision(device, port, dict(creds, ca=bytes.fromhex("3003020101")), expect="error 12")
            device.expect("TLS can't load the CA certificate")
            assert device.status()["state"] == "unprovisioned"
            passed.append("commit refuses a credential that TLS can't load, and says which")

            # Nothing is listening yet, so the device must back off, not spin or crash.
            provision(device, port, creds)
            # Each failure is logged, and a line that's being typed is then printed again. Half a hidden line must not be.
            device.command("tracegale hide", "hidden until")
            device.output = ""
            device.proc.stdin.write(b"tracegale cred key NOTAREALKEYNOTAREALKEY")
            device.expect("Can't connect", 40)
            device.pump(1)
            assert "NOTAREALKEY" not in device.output, device.output
            device.command("", "key: ")
            device.command("tracegale cred key clear", "key: 0 bytes")
            provision(device, port, creds)
            passed.append("what's typed after hide isn't shown, even when a log line comes in the middle")
            status = device.wait_status(lambda s: s["state"] == "backing off")
            # Zephyr v3.7 reports a refused connection as a failed handshake, so it shows as error 4 there.
            assert status["last error"].split()[0] in ("3", "4"), status
            passed.append("with no server, it reports a connection error and backs off")

            server = Server(folder, port, "good")
            try:
                # Asked again and again until it succeeds, it may be in its next attempt by then, so this waits for that to end too.
                device.wait_status(lambda s: s["successes"] != "0" and s["state"] == "idle", kick=True)
                stats = server.stats()
                assert stats["messages"] >= 1 and stats["malformed"] == 0, stats
                passed.append("once the server is up, it connects using runtime credentials, and the strict server accepts it")
                # A proxy that shares a port between services, as Traefik can, routes by this name.
                assert stats["sni"] == ["localhost"], stats
                passed.append("it sends the server's name at the start of TLS (SNI), so a proxy routing by name can route it")

                check_link(device)
                assert server.stats()["malformed"] == 0, server.stats()
                passed.append("its own check of the connection finds nothing wrong: every byte value, the largest message, and a wrong CA refused")

                out = device.command("tracegale status", "build id:")
                for secret in (base64.b64encode(creds["key"][:30]).decode()[:20],):
                    assert secret not in out
                passed.append("status doesn't show the private key")

                device.stop()
                device = Device(exe, flash)
                status = device.wait_status(lambda s: s["successes"] != "0")
                assert status["server"] == f"localhost:{port}", status
                passed.append("after a restart, it reconnects from stored credentials, with nothing sent again")
            finally:
                server.stop()

            behind = free_port()
            server = Server(folder, behind, "good")
            proxy = RudeProxy(behind)
            try:
                provision(device, proxy.port, creds)
                check_hang_ups(device, proxy, (1, 2, 3))
                assert server.stats()["malformed"] == 0, server.stats()
                passed.append("a server that hangs up without a goodbye, before any reply, doesn't hold the device up, and it gets through again")
            finally:
                proxy.close()
                server.stop()
            provision(device, port, creds)

            # Someone else's server at the same address must be refused during the handshake, before it gets any message.
            for kind, what in (("name", "for another name"), ("ca", "from another CA"), ("device", "that a device has")):
                impostor = Server(folder, port, "good", ("--impostor", kind))
                try:
                    end = time.time() + 40
                    while time.time() < end and not (impostor.state.exists() and impostor.stats()["refused"] > 0):
                        device.command("tracegale connect")
                        time.sleep(1)
                    stats = impostor.stats()
                    assert stats["refused"] > 0 and stats["connections"] == 0 and stats["messages"] == 0, (kind, stats)
                    status = device.wait_status(lambda s: s["last error"].startswith("4 (tls)"))
                    passed.append(f"a server with a certificate {what} gets a TLS error, and no messages")
                finally:
                    impostor.stop()
            # With CONFIG_TRACEGALE_CONNECT_BLOCKING, a call may take as long as connecting does.
            if "longest step" in status and "--connect-blocking" not in sys.argv:
                # The application's own loop runs it, and none of its calls waited for the network.
                assert int(status["longest step"].split()[0]) < 100, status
                passed.append(f"the application's own loop was held up for {status['longest step']} at the most")

            device.stop()
            server = Server(folder, port, "good")
            try:
                ended = check_damage(exe, flash, port, creds, 24)
            finally:
                server.stop()
            passed.append(f"with its storage damaged in 24 ways, it starts every time, and can be provisioned again ({ended})")
            device = Device(exe, flash)

            device.command("tracegale erase", "erased")
            device.stop()
            device = Device(exe, flash)
            time.sleep(1)
            status = device.status()
            assert status["state"] == "unprovisioned", status
            passed.append("erase forgets everything, including after a restart")
        finally:
            device.stop()
    for line in passed:
        print(f"PASS {line}")
    print(f"All {len(passed)} end-to-end checks passed.")


if __name__ == "__main__":
    main()
