#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""Reads the firmware with Clang's static analyzer, which follows the paths through each function and says where one would use memory it shouldn't.

Usage: analyze.py <build folder, configured with Clang and CMAKE_EXPORT_COMPILE_COMMANDS=ON>
Fails on any finding in the firmware's own files. A false alarm is best answered by making the code plainer.
"""
import json
import os
import shlex
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

OWN = Path(__file__).resolve().parents[2] / "firmware"
CHECKERS = "core,unix,deadcode,nullability,security,alpha.security.ArrayBound"
# These two only dislike memcpy, snprintf and strcpy as such, for whose sizes the others check.
NOT = "security.insecureAPI.DeprecatedOrUnsafeBufferHandling,security.insecureAPI.strcpy"


def analyze(command):
    args = [a for a in shlex.split(command["command"]) if a not in ("-c", "-Werror")]
    at = args.index("-o")
    del args[at:at + 2]
    done = subprocess.run([args[0], "--analyze", "-Xclang", "-analyzer-output=text", "-Xclang", f"-analyzer-checker={CHECKERS}", "-Xclang",
                           f"-analyzer-disable-checker={NOT}", *args[1:]], cwd=command["directory"], capture_output=True, text=True, check=False)
    if done.returncode != 0:
        raise SystemExit(f"{command['file']}: {done.stderr[-1500:]}")
    return done.stderr


def main():
    commands = [c for c in json.loads((Path(sys.argv[1]) / "compile_commands.json").read_text()) if Path(c["file"]).resolve().is_relative_to(OWN)]
    # A file is built once for each test program, with the same options for most.
    unique = {" ".join(a for a in shlex.split(c["command"]) if not a.endswith(".o")): c for c in commands}
    if len(unique) < 20:
        raise SystemExit(f"only {len(unique)} files to analyze in {sys.argv[1]}")
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        texts = list(pool.map(analyze, unique.values()))
    found = {}
    for text in texts:
        for block in text.split("\n"):
            if ": warning: " in block:
                where = Path(block.split(":")[0]).resolve()
                if where.is_relative_to(OWN):
                    found[f"{where.relative_to(OWN.parent)}:{block.split(':', 1)[1]}"] = True
    for line in sorted(found):
        print(line)
    if found:
        raise SystemExit(f"{len(found)} findings of the static analyzer")
    print(f"The static analyzer found nothing in {len(unique)} builds of the firmware's files.")


if __name__ == "__main__":
    main()
