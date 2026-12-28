#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""Turns a board survey (scripts/board-survey.sh) into docs/firmware/boards.md and the report's raw data.

Usage: survey_report.py <survey out folder> <zephyr folder> <boards.md to write> <data folder to write>
         [--hello-base <earlier twister.json>] [--connect-base <earlier twister.json>] [--base-commit <what those were built from>]

A --*-base report is a full run that a --retry-errors run only partly redid: entries in the newer report replace the
same board's entries in it.
"""
import argparse
import collections
import csv
import json
import re
from pathlib import Path

# Why a build ended in an error, from its log: (pattern, short cause, whose it is).
CAUSES = [
    (r"Tracegale: this build's TLS would use", "No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK", "chip"),
    (r"not found - Please check your toolchain", "Its toolchain isn't installed for the survey (audio DSPs)", "survey"),
    (r"CMAKE_C_COMPILER using the following names: clang|clang/generic\.cmake", "Needs the LLVM toolchain", "survey"),
    (r"sgdisk not found", "Needs the sgdisk host tool", "survey"),
    (r"openssl/sha\.h: No such file", "Needs OpenSSL's headers on the host, for TF-A's fiptool", "survey"),
    (r"No module named 'imgtool'", "Its TF-M build runs imgtool from another Python than the survey's", "survey"),
    (r"required nodelabel not found: slot0_partition", "The board's own files turn MCUboot on, but it has no MCUboot slots",
     "upstream"),
    (r"net_nic\.cmake", "The emulator variant has no network card", "board"),
    (r"overflowed by|will not fit in region|FLASH overflow|RAM overflow", "Too small for the whole stack", "board"),
    (r"mbedtls-asn1/include/mbedtls/oid\.h.*mbedtls_pk_type_t|mbedtls_pk_type_t", "MCUboot's ECDSA build fails for this "
     "board in upstream Zephyr; for the nRF91 series use the nRF Connect SDK", "upstream"),
    (r"mcuboot/.*undefined reference", "Its MCUboot fails to link in upstream Zephyr", "upstream"),
]


def load(path):
    return json.loads(Path(path).read_text())["testsuites"] if path else []


def merge(base, newer):
    """The newer entries replace the base's for the same platform and scenario."""
    by_key = {(t["platform"], t["name"]): t for t in base}
    for t in newer:
        by_key[(t["platform"], t["name"])] = t
    return list(by_key.values())


def build_log(out, stage_dirs, t):
    for d in stage_dirs:
        hits = sorted((out / d).glob(f"{t['platform'].replace('/', '_')}/*/out/apps/*/{t['name']}/build.log"))
        if hits:
            return hits[0].read_text(errors="replace")
    return ""


EMULATORS = re.compile(r"^(qemu_|fvp_|mps[234]|native_|nsim|renode|.*_renode)")


def cause(log, reason, board=""):
    text = log + "\n" + (reason or "")
    for pattern, short, whose in CAUSES:
        if re.search(pattern, text):
            # An emulator's random numbers needn't be secure; Tracegale's own tests allow them there explicitly.
            if whose == "chip" and EMULATORS.match(board):
                return "Emulator: TLS needs CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y, as Tracegale's own tests set", "emulator"
            return short, whose
    return "Not yet explained: " + (reason or "no log")[:80], "unknown"


def application(log, app):
    """The part of a build's log from the application's own link on. A build can make other images too, and prints the size of
    each: MCUboot, or Arm's TF-M, whose sizes the first survey took for the application's on some boards (found 2026-12-28)."""
    start = log.find(f"Performing build step for '{app}'")
    linked = re.compile(r"Linking CX*X? executable zephyr/zephyr\.elf").search(log, max(start, 0))
    return log[linked.end():] if linked else log


def sizes(log, app):
    """The linker's flash and RAM use. Boards name their regions differently: FLASH, ROM, or an XIP region. Espressif's chips
    put data and code that runs from RAM in two regions of the same SRAM, dram0_0_seg and iram0_0_seg, so their RAM is both."""
    log = application(log, app)

    def region(names):
        for name in names:
            # The linker writes a round figure as KB or MB, such as "192 KB".
            m = re.search(rf"^\s*{name}:\s+(\d+) (B|KB|MB) ", log, re.M | re.I)
            if m:
                return int(m.group(1)) * {"b": 1, "kb": 1024, "mb": 1024 * 1024}[m.group(2).lower()]
        return None
    ram = region(["RAM", "SRAM", "DRAM", "IRAM"])
    if ram is None and region(["dram0_0_seg"]) is not None:
        ram = region(["dram0_0_seg"]) + (region(["iram0_0_seg"]) or 0)
    return region(["FLASH", "ROM", "IROM", "XIP", "flash"]), ram


def vendors(zephyr):
    """Maps each board name to its vendor folder, from zephyr/boards/<vendor>/<board>/board.yml."""
    found = {}
    boards = zephyr / "boards"
    for yml in boards.rglob("board.yml"):
        vendor = yml.relative_to(boards).parts[0]
        for name in re.findall(r"^\s*-?\s*name:\s*(\S+)", yml.read_text(), re.M):
            found.setdefault(name, vendor)
    return found


def network_links(zephyr):
    """Maps each twister platform to its network links, from the "netif:<kind>" entries of its board file's supported list."""
    found = {}
    for yml in (zephyr / "boards").rglob("*.yaml"):
        text = yml.read_text(errors="replace")
        kinds = set(re.findall(r"^\s*-\s*netif:(\w+)", text, re.M))
        ident = re.search(r"^identifier:\s*(\S+)", text, re.M)
        if ident:
            found[ident.group(1)] = kinds
        elif yml.name == "twister.yaml":
            # A board-wide file, for every variant of the board in its folder.
            found.setdefault(yml.parent.name, kinds)
    return found


# Which build decides a board's whole-stack result, by its link. Ethernet needs nothing more; Wi-Fi and a cellular modem are
# built with their link turned on. Thread and serial aren't v1 links.
LINK_SCENARIO = {"modem": ".cellular", "wifi": ".wifi", "eth": ""}
LINK_NAME = {"modem": "Cellular", "wifi": "Wi-Fi", "eth": "Ethernet"}


def decide(rows, links):
    """One row per board for the whole stack: the build that includes the board's own link."""
    by_board = collections.defaultdict(list)
    for r in rows:
        by_board[r["board"]].append(r)
    decided = []
    for board, entries in by_board.items():
        # A board with one SoC is named without it in its board file ("frdm_k64f" for "frdm_k64f/mk64f12"), so shorter
        # forms of the name are tried too.
        parts = re.sub(r"@[^/]+", "", board).split("/")
        kinds = next((links["/".join(parts[:n])] for n in range(len(parts), 0, -1) if "/".join(parts[:n]) in links), set())
        link = next((k for k in ("modem", "wifi", "eth") if k in kinds), None)
        family = LINK_SCENARIO.get(link, "")

        def in_family(r):
            name = r["scenario"].removesuffix(".no_settings")
            return name == "survey.tracegale.connect" + family
        chosen = [r for r in entries if in_family(r)] or entries
        row = dict(min(chosen, key=lambda r: {"built": 0, "skipped": 1}.get(r["result"], 2)))
        row["link"] = LINK_NAME.get(link, "")
        if link is None and row["result"] == "built":
            row.update(result="other", cause="Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or "
                       "a serial link), so it can't reach the server in v1",
                       whose="board", flash=None, ram=None)
        decided.append(row)
    return decided


def main():
    p = argparse.ArgumentParser()
    p.add_argument("out", type=Path)
    p.add_argument("zephyr", type=Path)
    p.add_argument("doc", type=Path)
    p.add_argument("data", type=Path)
    p.add_argument("--hello-base")
    p.add_argument("--connect-base")
    p.add_argument("--base-commit", help="what the earlier reports were built from")
    a = p.parse_args()

    out = a.out
    hello = merge(load(a.hello_base), load(out / "twister-hello" / "twister.json"))
    connect = merge(load(a.connect_base), load(out / "twister-connect" / "twister.json"))
    hello_dirs = sorted((d.name for d in out.glob("twister-hello*") if d.is_dir()), key=lambda n: (n != "twister-hello", n))
    connect_dirs = sorted((d.name for d in out.glob("twister-connect*") if d.is_dir()),
                          key=lambda n: (n != "twister-connect", n))
    vendor_of = vendors(a.zephyr)
    commit = (out / "commit").read_text().strip() if (out / "commit").exists() else "unknown"
    # Each stage's own commit, when --only rebuilt one stage from a later commit than the other.
    stage_commits = {s: (out / f"commit-{s}").read_text().strip()[:7] for s in ("hello", "connect") if (out / f"commit-{s}").exists()}
    if len(set(stage_commits.values())) > 1:
        built_from = f"Tracegale commits `{stage_commits['hello']}` (the one line) and `{stage_commits['connect']}` (the whole stack)"
    else:
        built_from = f"Tracegale commit `{commit[:7]}`"
    if a.base_commit:
        built_from = f"Tracegale commit `{a.base_commit[:7]}`, and those that failed once more from `{commit[:7]}`"
    meta = json.loads((out / "twister-connect" / "twister.json").read_text())["environment"]

    a.data.mkdir(parents=True, exist_ok=True)
    rows = []
    for stage, entries, dirs in (("hello", hello, hello_dirs), ("connect", connect, connect_dirs)):
        for t in entries:
            log = build_log(out, dirs, t)
            if t["status"] in ("not run", "passed"):
                result, why, whose = "built", "", ""
            elif t["status"] == "skipped":
                result = "skipped"
                why, whose = cause(log, t.get("reason"), t["platform"])
            else:
                result = "error"
                why, whose = cause(log, t.get("reason"), t["platform"])
            flash, ram = sizes(log, stage) if result == "built" else (None, None)
            rows.append({"stage": stage, "board": t["platform"], "vendor": vendor_of.get(t["platform"].split("/")[0].split("@")[0], "?"),
                         "arch": t.get("arch", ""), "scenario": t["name"], "result": result, "cause": why, "whose": whose,
                         "flash": flash, "ram": ram})
    with (a.data / "boards.csv").open("w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0]))
        w.writeheader()
        w.writerows(sorted(rows, key=lambda r: (r["stage"], r["vendor"], r["board"])))

    links = network_links(a.zephyr)
    board_rows = [r for r in rows if r["stage"] == "hello"] + decide([r for r in rows if r["stage"] == "connect"], links)

    # One record per board, as the board finder page shows them: the one line's result, and the whole stack's with its link.
    summary = {}
    for r in board_rows:
        entry = summary.setdefault(r["board"], {"board": r["board"], "vendor": r["vendor"], "arch": r["arch"]})
        if r["stage"] == "hello":
            entry["hello"], entry["hello_cause"] = r["result"], r["cause"]
        else:
            entry.update(connect=r["result"], connect_cause=r["cause"], link=r.get("link", ""), whose=r["whose"],
                         flash=r["flash"], ram=r["ram"], settings_off=r["scenario"].endswith("no_settings"))
    (a.data / "boards.json").write_text(json.dumps(sorted(summary.values(), key=lambda e: (e["vendor"].lower(), e["board"])), indent=1) + "\n")

    def count(stage):
        c = collections.Counter(r["result"] for r in board_rows if r["stage"] == stage)
        # "other" is a board whose only network v1 can't use: not a build error, so it has its own column.
        return c["built"], c["other"], c["skipped"], c["error"], sum(c.values())

    h_built, h_nolink, h_skip, h_err, h_total = count("hello")
    c_built, c_nolink, c_skip, c_err, c_total = count("connect")
    lines = [
        "# Boards",
        "",
        f"Tracegale was built for every board Zephyr {meta.get('zephyr_version', '')} supports, with "
        f"`scripts/board-survey.sh`, from {built_from}, on {meta.get('run_date', '')[:10]}. Building isn't",
        "running: a board listed as built compiles and links with Tracegale, and real hardware is tested separately (see",
        "[README.md](README.md)). Report: [the second board survey](../reports/2026-12-28-board-survey.md).",
        "",
        "Building misses what only shows when the firmware runs. On an ESP32-S2, which built, `tracegale status` faulted reading",
        "the build ID, until 1.0.0-rc.3 moved it to where Espressif's chips can read flash; see",
        "[the report](../reports/2026-11-23-developer-feedback.md). A RAM figure on an Espressif chip is its data and its code",
        "in RAM together, which share the same memory; Wi-Fi then takes much of what's left, at run time.",
        "",
        "## Summary",
        "",
        "| | Built | No v1 network | Too small or filtered | Errors | Total |",
        "|---|---|---|---|---|---|",
        f"| `CONFIG_TRACEGALE=y` on every board (`samples/hello`) | {h_built} | {h_nolink or '-'} | {h_skip} | {h_err} | {h_total} |",
        f"| The whole stack on every board with a network interface, with its own link (`samples/connect`) | {c_built} | "
        f"{c_nolink} | {c_skip} | {c_err} | {c_total} |",
        "",
        "No v1 network: the board's only network is Thread, IEEE 802.15.4 or a serial link, which Tracegale v1 doesn't use.",
        "Most errors are boards without a secure random number source turned on upstream, which Tracegale refuses on purpose.",
        "",
        "## Why some don't build",
        "",
        "| Cause | `hello` | `connect` | Whose |",
        "|---|---|---|---|",
    ]
    causes = collections.defaultdict(lambda: [0, 0, ""])
    for r in board_rows:
        if r["result"] == "built":
            continue
        entry = causes[r["cause"]]
        entry[0 if r["stage"] == "hello" else 1] += 1
        entry[2] = r["whose"]
    whose_text = {"chip": "No random number driver turned on upstream, so Tracegale refuses TLS that could be broken",
                  "survey": "The survey's setup, not the board", "board": "The board or emulator",
                  "emulator": "An emulator, where only tests may use insecure random numbers",
                  "upstream": "Zephyr or MCUboot upstream", "unknown": "To investigate"}
    for why, (n_hello, n_connect, whose) in sorted(causes.items(), key=lambda kv: -(kv[1][0] + kv[1][1])):
        lines.append(f"| {why} | {n_hello} | {n_connect} | {whose_text.get(whose, whose)} |")
    lines += [
        "",
        "## The whole stack, board by board",
        "",
        "`samples/connect` with Tracegale's defaults: HTTPS, crash reports, metrics, logs and, where the board has MCUboot,",
        "updates, built with the board's own link: Ethernet as it comes, Wi-Fi with `CONFIG_WIFI=y`, and a cellular modem",
        "with `overlay-cellular.conf`. Sizes are the whole image, application and Zephyr included, from the linker; what Tracegale itself adds is in",
        "[README.md](README.md), \"What it costs\". Boards without a `storage_partition` were built with settings off. A blank",
        "size means the linker reported none: `native_sim` runs on the host, and a few multi-image boards report elsewhere.",
        "",
        "| Vendor | Board | Link | Result | Flash | RAM |",
        "|---|---|---|---|---|---|",
    ]
    for r in sorted((r for r in board_rows if r["stage"] == "connect"), key=lambda r: (r["vendor"], r["board"])):
        result = "Built" if r["result"] == "built" else r["cause"]
        if r["scenario"].endswith("no_settings") and r["result"] == "built":
            result += ", settings off"
        flash = f"{r['flash']:,}" if r["flash"] else ""
        ram = f"{r['ram']:,}" if r["ram"] else ""
        lines.append(f"| {r['vendor']} | `{r['board']}` | {r['link']} | {result} | {flash} | {ram} |")
    lines += [
        "",
        "## `CONFIG_TRACEGALE=y` on every other board",
        "",
        f"Of the {h_total} board configurations, {h_built} built `samples/hello`. Those that didn't are:",
        "",
        "| Vendor | Board | Cause |",
        "|---|---|---|",
    ]
    for r in sorted((r for r in board_rows if r["stage"] == "hello" and r["result"] != "built"),
                    key=lambda r: (r["vendor"], r["board"])):
        lines.append(f"| {r['vendor']} | `{r['board']}` | {r['cause']} |")
    lines += ["", f"Every board, with its result, is in [boards.csv](../reports/data/2026-12-28-board-survey/boards.csv).", ""]
    a.doc.write_text("\n".join(lines))
    print(f"hello: {h_built} built, {h_skip} skipped, {h_err} errors of {h_total}; "
          f"connect: {c_built} built, {c_skip} skipped, {c_err} errors of {c_total}")
    unexplained = [r for r in board_rows if r["whose"] == "unknown"]
    for r in unexplained[:40]:
        print("unexplained:", r["stage"], r["board"], r["cause"])


if __name__ == "__main__":
    main()
