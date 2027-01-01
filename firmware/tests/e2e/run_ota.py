#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""
End-to-end over-the-air updates, with the real MCUboot.

An emulated Arm board (QEMU's mps2-an385) runs MCUboot and the connect sample from a flash that's a file, so a
killed emulator is a power cut. The device is provisioned through its shell, and updated over HTTPS with client
certificates by the specification's server. Nothing is faked on the device: MCUboot checks signatures, swaps the
images, and puts the old image back when the new one isn't confirmed.

What it proves:

1. An update that loses power in the middle continues where it stopped, installs, and is confirmed.
2. An older image is refused, and the image that's already running isn't downloaded again.
3. After an update that failed or was refused, the device waits before it takes another.
4. An image that can't reach the server is rolled back, and the old image reports it.
5. An image signed with another key never runs.
6. A download whose connection drops continues, and one with a damaged piece is reported and never installed.
7. An image on trial that another updater installed gets the same trial: it's kept once it has reached the server, with an update
   waiting there, and goes back if it can't.
8. A power cut at any moment while MCUboot swaps two images, or while it takes up a swap that was cut before, leaves a device that
   starts and checks in.

With encrypted images (--next, --bad and --wrong-key), all of it holds although MCUboot decrypts what was downloaded: the
device still knows which image it runs. The first image isn't encrypted, as one programmed at the factory isn't.

Usage: run_ota.py --mcuboot BIN --base BIN --next BIN --bad BIN --wrong-key BIN [--image-start BYTES]
--image-start is where MCUboot expects a new image in the second slot: 4096 for swap using offset, which keeps the first sector free.
"""

import argparse
import mmap
import os
import random
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import run_e2e as e  # noqa: E402

# The layout in ota/flash.dtsi.
FLASH_SIZE = 16 << 20
SLOT0, SLOT1, SLOT_SIZE = 0x20000, 0x120000, 0x100000
# The end of a slot whose image MCUboot should try.
BOOT_MAGIC = bytes.fromhex("77c295f360d2ef7f3552500f2cb67980")
# The address of the emulator's host, as the device sees it.
HOST = "10.0.2.2"

INSTALLED, NOT_STARTED, REVERTED, DAMAGED, DOWNGRADE = 1, 2, 3, 4, 7


class Rig(e.Device):
    """The board. Its flash is the file, which outlives the emulator. network is what connects it, for QEMU: straight to this machine,
    unless it's something else, such as cable.py's Cable. until is what its console says once it's ready."""

    def __init__(self, folder, flash, network=("-nic", "user,model=lan9118"), until="uart:~$"):
        command = [e.find_qemu("qemu-system-arm"), "-cpu", "cortex-m3", "-machine", "mps2-an385,memory-backend=flash",
                   "-object", f"memory-backend-file,id=flash,size={FLASH_SIZE},mem-path={flash},share=on",
                   # The CPU reads its first stack pointer and address at 0, where this board has other memory.
                   "-device", f"loader,file={folder / 'vectors.bin'},addr=0x0,force-raw=on",
                   "-nographic", "-serial", "stdio", "-monitor", "none", *network]
        self.proc = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                     bufsize=0)
        self.output = ""
        self.expect(until, 30)


def first_slot(flash, size):
    """While the board is off: the first bytes of the slot that runs."""
    with open(flash, "rb") as f:
        f.seek(SLOT0)
        return f.read(size)


def cut_in_swap(folder, flash, seconds, images):
    """Starts the board, and cuts its power this long after MCUboot begins to swap the images. True if that was in the middle of it: the
    first slot then holds none of them whole."""
    board = Rig(folder, flash, until="Swap type: ")
    end = time.time() + 30
    while "Starting swap" not in board.output and "Jumping to" not in board.output:
        assert time.time() < end, board.output[-1500:]
        board.pump(0.02)
    time.sleep(seconds)
    board.stop()
    return not any(first_slot(flash, len(image)) == image for image in images)


def steps_done(view, first):
    """How far a swap using offset is: MCUboot marks each step at the end of the first slot, two for each sector, 4 bytes apart."""
    return sum(1 for at in range(first, SLOT0 + SLOT_SIZE - 64, 4) if view[at] != 0xFF and at < first + 2048)


def cut_at_steps(folder, whole, image, start):
    """Cuts the power right after each of the swap's last steps, one cut for each new board, which then has to start. MCUboot up to 2.5.2
    picks the wrong image header in the last sector, and with a first encrypted update the board never starts again: see
    firmware/patches/mcuboot-swap-offset-last-sector.patch."""
    flash = folder / "steps.bin"

    def board(until):
        flash.write_bytes(whole)
        other_updater_installs(flash, image, start)
        return Rig(folder, flash, until=until)

    board("uart:~$").stop()
    end = flash.read_bytes()[SLOT0 + SLOT_SIZE - 4096:SLOT0 + SLOT_SIZE]
    first = SLOT0 + SLOT_SIZE - 4096 + next(i for i, byte in enumerate(end) if byte != 0xFF)
    steps = steps_done(flash.read_bytes(), first)
    reached = set()
    for step in range(steps - 3, steps + 1):
        for _ in range(5):
            rig = board("Swap type: ")
            with open(flash, "rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as view:
                limit = time.time() + 30
                while view[first + 4 * (step - 1)] == 0xFF:
                    assert time.time() < limit, rig.output[-1500:]
                rig.proc.kill()
                rig.proc.wait()
                at = steps_done(view, first)
            reached.add(at)
            Rig(folder, flash).stop()
            if at == step:
                break
    # The one that matters: the last sector of the old image wasn't yet put aside.
    assert steps - 2 in reached, f"cut only after {sorted(reached)} of {steps} steps"
    return steps, sorted(reached)


def wait_device(device, check, seconds, kick=False):
    """Like Device.wait_status, for a device that may restart while it's asked."""
    end = time.time() + seconds
    last = {}
    while time.time() < end:
        try:
            last = device.status()
            if check(last):
                return last
            if kick:
                device.command("tracegale connect")
        except AssertionError:
            pass
        time.sleep(0.5)
    raise AssertionError(f"the device never reached the expected state: {last}\n{device.output[-1500:]}")


def wait_server(server, check, seconds, device=None):
    end = time.time() + seconds
    last = {}
    while time.time() < end:
        last = server.stats()
        if check(last):
            return last
        if device:
            # Keeps the output moving, so a full pipe never stops the emulator.
            device.pump(0.2)
        else:
            time.sleep(0.2)
    tail = device.output[-1500:] if device else ""
    raise AssertionError(f"the server never saw the expected messages: {last}\n{tail}")


def kick_until_result(server, device, seconds):
    """Has the device check in again and again until the server has a result from it."""
    end = time.time() + seconds
    while not server.stats()["image_results"]:
        assert time.time() < end, f"no result: {server.stats()}\n{device.output[-1500:]}"
        try:
            device.command("tracegale connect")
        except AssertionError:
            # Restarting.
            pass
        device.pump(2)
    return server.stats()


def held(server, device):
    """True if the device checks in and, although the server announces an update, doesn't ask for it."""
    successes = int(device.status()["successes"])
    wait_device(device, lambda s: int(s["successes"]) > successes, 30, kick=True)
    return server.stats()["image_checks"] == 0


def other_updater_installs(flash, image, start):
    """While the board is off: what another updater, such as MCUmgr, leaves behind. Tracegale has no record of it."""
    slot = bytearray(b"\xff" * SLOT_SIZE)
    slot[start:start + len(image)] = image
    slot[-len(BOOT_MAGIC):] = BOOT_MAGIC
    with open(flash, "r+b") as f:
        f.seek(SLOT1)
        f.write(slot)


def outcomes(stats):
    return [result["outcome"] for result in stats["image_results"]]


def run(args):
    # The board's flash is a file that the emulator maps. On a busy disk, each write could stop the whole board for seconds.
    with tempfile.TemporaryDirectory(dir="/dev/shm" if os.access("/dev/shm", os.W_OK) else None) as tmp:
        folder = Path(tmp)
        creds_dir = folder / "good"
        creds_dir.mkdir()
        e.new_ca(creds_dir, "ca")
        e.issue(creds_dir, "device", "tg-e2e-device", "ca")
        # The server's certificate names the address the device connects to.
        key, csr, ext = creds_dir / "server.key", creds_dir / "server.csr", creds_dir / "server.ext"
        e.openssl("ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", str(key))
        e.openssl("req", "-new", "-key", str(key), "-subj", "/CN=tracegale-e2e", "-out", str(csr))
        ext.write_text(f"subjectAltName=IP:{HOST}\n")
        e.openssl("x509", "-req", "-in", str(csr), "-CA", str(creds_dir / "ca.pem"), "-CAkey", str(creds_dir / "ca.key"),
                  "-CAcreateserial", "-days", "2", "-sha256", "-extfile", str(ext), "-out", str(creds_dir / "server.pem"))
        creds = {"ca": e.der(creds_dir, "ca", "cert"), "cert": e.der(creds_dir, "device", "cert"),
                 "key": e.der(creds_dir, "device", "key")}

        boot = args.mcuboot.read_bytes()
        base, newer = args.base.read_bytes(), args.next.read_bytes()
        flash = folder / "flash.bin"
        data = bytearray(b"\xff" * FLASH_SIZE)
        data[0:len(boot)] = boot
        data[SLOT0:SLOT0 + len(base)] = base
        flash.write_bytes(data)
        (folder / "vectors.bin").write_bytes(boot[:8])

        port = e.free_port()
        ref = 10

        def serve(image=None, delay=0, faults=()):
            nonlocal ref
            ref += 1
            extra = ["--image", str(image), "--image-ref", str(ref), "--data-delay", str(delay)] if image else []
            for fault in faults:
                extra += ["--fault", fault]
            return e.Server(folder, port, "good", extra)

        server = serve()
        device = Rig(folder, flash)
        try:
            e.provision(device, port, creds, host=HOST)
            status = wait_device(device, lambda s: s.get("successes", "0") != "0", 90, kick=True)
            assert status["firmware"] == "1.2.0" and status["update"].startswith("none"), status
            assert server.stats()["image_checks"] == 0, "the device asked for an update that nobody announced"
            print("ok: the first image checks in, and asks for no update")

            # 1. An update, with the power cut in the middle.
            server.stop()
            server = serve(args.next, delay=0.05)
            device.command("tracegale connect")
            wait_device(device, lambda s: s["update"].startswith("downloading") and int(s["update"].split()[1]) >= 60000, 120)
            device.stop()
            before = server.stats()["image_bytes"]
            assert 60000 <= before < len(newer), before
            device = Rig(folder, flash)
            stats = wait_server(server, lambda s: s["image_results"], 180, device)
            assert outcomes(stats) == [INSTALLED], stats["image_results"]
            # A resumed download repeats at most one flash page and the block that was on its way.
            assert stats["image_bytes"] <= len(newer) + 8192, (stats["image_bytes"], len(newer))
            status = wait_device(device, lambda s: s["update"].startswith("none"), 30)
            assert status["firmware"] == "1.3.0" and status["last update result"] == str(INSTALLED), status
            print(f"ok: an update continued after a power cut at {before} of {len(newer)} bytes, "
                  f"and {stats['image_bytes'] - len(newer)} bytes were sent twice")

            # The image was confirmed, so it stays through another power cut.
            device.stop()
            device = Rig(folder, flash)
            status = wait_device(device, lambda s: s.get("successes", "0") != "0", 60)
            assert status["firmware"] == "1.3.0", status
            print("ok: the new image is still there after a power cut")

            # 2 and 3. An older image, and then the same image again.
            server.stop()
            server = serve(args.base)
            device.command("tracegale connect")
            stats = wait_server(server, lambda s: s["image_results"], 60, device)
            assert outcomes(stats) == [DOWNGRADE] and stats["image_gets"] == 1, stats
            server.stop()
            print("ok: an older image is refused after its first block")
            server = serve(args.next)
            # The slot was erased for the older image. So that a server can't have that done again and again, the
            # device now waits, here 20 seconds from the refusal.
            assert held(server, device), "the device didn't wait after a refused update"
            stats = kick_until_result(server, device, 60)
            assert outcomes(stats) == [INSTALLED] and stats["image_gets"] == 0, stats
            print("ok: the device waited after that, and then didn't download the image that it's running")

            # 4. An image that can't reach the server.
            server.stop()
            server = serve(args.bad)
            size = len(args.bad.read_bytes())
            # Timed from the request for a check-in, since the emulator downloads faster than the server is asked how far it is.
            # The figure says nothing about a real link.
            start = time.time()
            device.command("tracegale connect")
            wait_server(server, lambda s: s["image_bytes"] >= size, 180, device)
            seconds = time.time() - start
            wait_device(device, lambda s: s.get("firmware") == "1.4.0" and s["update"].startswith("testing"), 60)
            print(f"ok: {size} bytes downloaded in {seconds:.1f} s on the emulator, and the image is being tested")
            stats = wait_server(server, lambda s: s["image_results"], 120, device)
            assert outcomes(stats) == [REVERTED], stats["image_results"]
            status = wait_device(device, lambda s: s["update"].startswith("none"), 30)
            assert status["firmware"] == "1.3.0" and status["last update result"] == str(REVERTED), status
            print("ok: an image that can't reach the server was rolled back, and the old image reported it")

            # 5. An image signed with another key, offered while the device still waits after the failure.
            server.stop()
            server = serve(args.wrong_key)
            assert held(server, device), "the device didn't wait after a failed update"
            print("ok: after a failed update the device waits before it asks again")
            stats = kick_until_result(server, device, 180)
            assert outcomes(stats) == [NOT_STARTED] and stats["image_bytes"] >= len(args.wrong_key.read_bytes()), stats
            status = wait_device(device, lambda s: s["update"].startswith("none"), 30)
            assert status["firmware"] == "1.3.0", status
            print("ok: an image signed with another key was downloaded, and MCUboot refused to run it")

            # 6. A bad link and a damaged piece. The image is one that the device would take.
            server.stop()
            server = serve(args.bad, faults=("drop@3", "damage@5"))
            stats = kick_until_result(server, device, 180)
            assert stats["faults"] == ["drop@3", "damage@5"] and outcomes(stats) == [DAMAGED], stats
            assert size <= stats["image_bytes"] <= size + 8192, (stats["image_bytes"], size)
            status = wait_device(device, lambda s: s["update"].startswith("none"), 30)
            assert status["firmware"] == "1.3.0" and status["last update result"] == str(DAMAGED), status
            print("ok: a download continued after its connection dropped, and one with a damaged piece was reported and not installed")
            print(f"Stack free: {status.get('stack free', 'unknown')} bytes")
            if "longest step" in status:
                # The application's own loop runs it. The emulated flash takes no time, so this finds only a call that waited.
                assert int(status["longest step"].split()[0]) < 500, status
                print(f"ok: through the last download, the application's own loop was held up for {status['longest step']} at the most")

            # 7. Another updater's images: the first, with a newer one waiting on the server, and one that can't reach it.
            server.stop()
            device.stop()
            other_updater_installs(flash, args.base.read_bytes(), args.image_start)
            device = Rig(folder, flash)
            status = wait_device(device, lambda s: s.get("update", "").startswith("testing"), 30)
            assert status["firmware"] == "1.2.0", status
            server = serve(args.next)
            stats = kick_until_result(server, device, 240)
            assert outcomes(stats) == [INSTALLED], (stats, device.output[-3000:])
            status = wait_device(device, lambda s: s["update"].startswith("none"), 30)
            assert status["firmware"] == "1.3.0", status
            print("ok: an image that another updater put on trial was kept once it reached the server, and then updated")
            device.stop()
            other_updater_installs(flash, args.bad.read_bytes(), args.image_start)
            device = Rig(folder, flash)
            status = wait_device(device, lambda s: s.get("firmware") == "1.4.0", 60)
            assert status["update"].startswith("testing"), status
            wait_device(device, lambda s: s.get("firmware") == "1.3.0" and s["update"].startswith("none"), 120)
            print("ok: one that couldn't reach the server went back to the image before it")

            # 8. The power goes while MCUboot swaps the images, which takes about half a second with flash as slow as a real one's.
            device.stop()
            # Read back, since an encrypted image is another one once it's installed.
            images = (base, first_slot(flash, len(newer)))
            dice, cuts = random.Random(1), 0
            for n in range(12):
                other_updater_installs(flash, (args.next if n % 2 else args.base).read_bytes(), args.image_start)
                for _ in range(1 + n % 3):
                    cuts += cut_in_swap(folder, flash, dice.uniform(0, 0.5), images)
                device = Rig(folder, flash)
                status = wait_device(device, lambda s: "firmware" in s, 30)
                assert status["firmware"] in ("1.2.0", "1.3.0"), status
                device.stop()
            assert cuts > 5, f"only {cuts} of the cuts came during a swap"
            device = Rig(folder, flash)
            wait_device(device, lambda s: s.get("successes", "0") != "0", 90, kick=True)
            print(f"ok: {cuts} power cuts in the middle of MCUboot's swap, and the device always started, and checks in")

            # 9. The same at chosen steps, on a board that was programmed over a cable and gets its first update.
            if args.image_start:
                steps, reached = cut_at_steps(folder, bytes(data), newer, args.image_start)
                print(f"ok: a cut after each of the swap's last steps, {reached} of {steps}, and the board always started")
        finally:
            device.stop()
            server.stop()
    print("PASS")


def main():
    p = argparse.ArgumentParser()
    for name in ("mcuboot", "base", "next", "bad", "wrong-key"):
        p.add_argument(f"--{name}", type=Path, required=True)
    p.add_argument("--image-start", type=int, default=0)
    run(p.parse_args())


if __name__ == "__main__":
    main()
