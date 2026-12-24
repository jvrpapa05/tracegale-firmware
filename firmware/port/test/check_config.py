#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""Checks that firmware/port/tracegale_config.example.h has the defaults that Kconfig has, so that a device without Zephyr behaves as
one with it. Usage: check_config.py"""
import re
import sys
from pathlib import Path

FIRMWARE = Path(__file__).resolve().parents[2]
# What an application gives itself.
OWN = {"TRACEGALE_HARDWARE", "TRACEGALE_ENROLL_TOKEN"}


def main():
    defaults = {}
    for block in re.split(r"\n(?=\t*(?:menu)?config )", (FIRMWARE / "Kconfig").read_text()):
        name = re.match(r"\s*(?:menu)?config (TRACEGALE\w*)", block)
        if name:
            defaults[name[1]] = re.findall(r"^\s*default (.*?)(?: if .*)?$", block, re.M)
    wrong = []
    example = {}
    for name, value in re.findall(r"^#define CONFIG_(TRACEGALE\w*) (.*)$", (FIRMWARE / "port" / "tracegale_config.example.h").read_text(), re.M):
        example.setdefault(name, []).append(value)
    for name, values in example.items():
        if name in OWN:
            continue
        if name not in defaults:
            # tg_port_log()'s level is Zephyr's own log setting there.
            if name != "TRACEGALE_LOG_LEVEL":
                wrong.append(f"{name} isn't in Kconfig")
            continue
        want = ["1" if d == "y" else "CONFIG_" + d if d.startswith("TRACEGALE_") else d for d in defaults[name]]
        # An option without a default there is a choice, or follows from one.
        if want and sorted(set(values)) != sorted(set(want)):
            wrong.append(f"{name} is {', '.join(values)} in the example and {', '.join(want)} in Kconfig")
    for line in wrong:
        print(line, file=sys.stderr)
    print(f"{len(example)} options compared with Kconfig, {len(wrong)} wrong.")
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
