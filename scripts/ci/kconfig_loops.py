#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""Reads the options of every board Zephyr has, together with Tracegale's, and fails if they form a dependency loop.

A loop stops the build before anything compiles, and only on the boards whose own files are part of it, so building a few boards
misses it: from 1.0.0-rc.2 to rc.41, enrollment made one on 13 boards of one vendor with Zephyr v4.5, found by building for every
board (2026-12-28). This takes seconds. It reads all boards at once, as Zephyr's own compliance check does, so it could also
report a loop that needs two boards' files, which no build has.

Usage: kconfig_loops.py <build folder of any application with Tracegale, configured without sysbuild>
"""
import os
import shlex
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

# Boards whose own files make a loop in some Zephyr version, without Tracegale: this one depends on itself in v4.1 and v4.2.
SKIPPED = {"xg24_ek2703a"}


def build_environment(build):
    """What Zephyr's own Kconfig tools get in this build, from its menuconfig target. The names differ between versions."""
    commands = subprocess.run(["ninja", "-C", str(build), "-t", "commands", "menuconfig"], check=True, capture_output=True,
                              text=True).stdout.splitlines()
    words = shlex.split(commands[-1])
    env = {}
    for word in words[words.index("env") + 1:]:
        name, equals, value = word.partition("=")
        if not equals or not name.replace("_", "").isalnum():
            break
        env[name] = value
    return env


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    env = build_environment(Path(sys.argv[1]).resolve())
    zephyr = Path(env["srctree"])
    # The nRF Connect SDK keeps boards of its own in a module.
    roots = [zephyr] + sorted({Path(v) for k, v in env.items() if k.startswith("ZEPHYR_") and k.endswith("_MODULE_DIR") and v})
    board_dir = "KCONFIG_BOARD_DIR" if "KCONFIG_BOARD_DIR" in env else "BOARD_DIR"
    with tempfile.TemporaryDirectory(prefix="kconfig-loops-") as tmp:
        folder = Path(tmp) / "Kconfig"
        shutil.copytree(env["KCONFIG_BINARY_DIR"], folder)
        boards = Path(tmp) / "boards"
        boards.mkdir()
        for kind in ("Kconfig.defconfig", "Kconfig"):
            files = [f for root in roots for f in sorted((root / "boards").rglob(kind))
                     if "shields" not in f.parts and f.parent != root / "boards" and f.parent.name not in SKIPPED]
            (boards / kind).write_text("".join(f'source "{f}"\n' for f in files))
            if kind == "Kconfig.defconfig":
                count = len(files)
        if count < 100:
            sys.exit(f"Only {count} boards' options found in {zephyr}/boards: Zephyr's folders may have changed.")
        os.environ.update(env)
        os.environ.update({"KCONFIG_BINARY_DIR": str(folder), board_dir: str(boards)})
        os.chdir(zephyr)
        sys.path.insert(0, str(zephyr / "scripts" / "kconfig"))
        import kconfiglib
        try:
            kconf = kconfiglib.Kconfig("Kconfig", warn=False)
        except kconfiglib.KconfigError as e:
            sys.exit(f"Tracegale's options and Zephyr's don't go together on some board:\n{e}")
        if "TRACEGALE" not in kconf.syms or not kconf.syms["TRACEGALE"].nodes:
            sys.exit("This build doesn't have Tracegale's options, so the check says nothing about them.")
    print(f"The options of {count} boards, read together with Tracegale's: no dependency loop.")


if __name__ == "__main__":
    main()
