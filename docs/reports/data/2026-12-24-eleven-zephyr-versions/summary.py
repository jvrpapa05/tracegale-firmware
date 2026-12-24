# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""Pulls each version's results out of a full check's log: unit tests, end-to-end checks, QEMU runs, RAM, and what failed."""
import re
import sys

ansi = re.compile(r"\x1b\[[0-9;]*m")
section, order, out = None, [], {}
for raw in open(sys.argv[1], errors="replace"):
    for line in ansi.sub("", raw).replace("\r", "\n").split("\n"):
        line = line.rstrip()
        m = re.match(r"^== (.*)", line)
        if m:
            section = m.group(1)
            if section not in out:
                order.append(section)
                out[section] = []
            continue
        if section is None:
            continue
        keep = (re.match(r"^PASS |^All [0-9]+ |^All local|^FAILED on|^FATAL ERROR|^AssertionError|^ok  \t|^FAIL|^--- FAIL", line)
                or "test configurations passed" in line or "test cases passed" in line or "test cases were executed" in line or "overflowed by" in line
                or re.match(r"^\s+RAM:\s", line) or line.startswith("Sysbuild check passed") or "error: static assertion" in line
                or "Aborting due to Kconfig warnings" in line)
        if keep:
            out[section].append(re.sub(r"/root/[^ ]*/(?=[^/ ]+)|github\.com/[^/ ]+/[^/ ]+/", "", line.strip())[:230])
for name in order:
    lines = out[name]
    if not lines:
        continue
    print(f"== {name}")
    # RAM lines are many; the one before a QEMU run is the one that matters.
    for i, line in enumerate(lines):
        if line.startswith("RAM:") and not (i + 1 < len(lines) and "64 KB of RAM connects" in lines[i + 1]):
            continue
        print("  " + line)
