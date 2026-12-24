#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
#
# Prints the Tracegale menu as menuconfig shows it for one Zephyr build directory, indented as menuconfig nests it, with a
# count of the entries on its first page. Usage: kconfig_tree.py BUILD_DIR [OLD=NEW ...], where each OLD=NEW swaps a path in
# the build's environment, to read another copy of a module's Kconfig with the same build.
import os, re, shlex, subprocess, sys
build = sys.argv[1]
line = next(l for l in open(os.path.join(build, 'build.ninja')) if 'menuconfig.py' in l)
words = shlex.split(line.split('COMMAND = ', 1)[1].split('&&', 1)[1])
env = dict(os.environ)
i = words.index('env') + 1
while '=' in words[i]:
    k, v = words[i].split('=', 1); env[k] = v; i += 1
python, kconfig_file = words[i], words[-1]
for swap in sys.argv[2:]:
    old, new = swap.split('=', 1)
    env = {k: v.replace(old, new) for k, v in env.items()}
code = r'''
import sys, os
sys.path.insert(0, os.path.join(os.environ["ZEPHYR_BASE"], "scripts", "kconfig"))
import kconfiglib
kc = kconfiglib.Kconfig(sys.argv[1], warn=False)
kc.load_config(sys.argv[2])
top = kc.syms["TRACEGALE"].nodes[0]
count = [0, 0]
def walk(node, depth):
    while node:
        item = node.item
        visible = node.prompt and kconfiglib.expr_value(node.prompt[1])
        if visible:
            name = item.name if isinstance(item, (kconfiglib.Symbol, kconfiglib.Choice)) and item.name else ""
            kind = "menu" if item == kconfiglib.MENU else ("choice" if isinstance(item, kconfiglib.Choice) else "")
            print("  " * depth + node.prompt[0] + (f"  [{name}]" if name else "") + (f"  ({kind})" if kind else ""))
            count[0 if depth == 1 else 1] += 1
        if node.list and visible:
            # menuconfig shows a menu's or a menuconfig symbol's children on its own page, and other children indented
            walk(node.list, depth + 1)
        node = node.next
walk(top.list, 1)
print(f"-- {count[0]} entries on the first page, {count[0]+count[1]} visible in all", file=sys.stderr)
'''
os.chdir(os.path.join(build, 'zephyr', 'kconfig'))
sys.exit(subprocess.call([python, '-c', code, kconfig_file, os.path.join(build, 'zephyr', '.config')], env=env))
