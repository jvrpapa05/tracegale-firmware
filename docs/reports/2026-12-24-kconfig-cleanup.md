# Cleaning up the firmware's options

**Headline:** The first page of Tracegale's menu in `menuconfig` went from 39 entries to 15, without renaming anything, so no
project's configuration breaks for that. Every one of Tracegale's 73 options is read by the code. Two were unnecessary and are
gone: CPU and network metrics are now reported whenever the application keeps those statistics. Two more appear only when they
do something.

## What was reviewed

- Feedback from an outside team, dated 24 December 2026 and written against 1.0.0-rc.19. They run check-ins from their own
  work queue with `CONFIG_TRACEGALE_AUTOSTART=n`, and found options offered that nothing reads in that setup.
- Every option in `firmware/Kconfig`: whether it has a prompt, which source files read it, and what our tests, samples, docs
  and the server's generated build files set (`data/2026-12-24-kconfig-cleanup/options.tsv`).
- The menu itself, as `menuconfig` shows it, for a full product build: HTTPS, updates with encrypted images, crash reports,
  metrics, logs, enrollment and the shell (`scripts/kconfig_tree.py`).

## Findings and decisions

| Finding | Decision | Why |
|---|---|---|
| 39 entries on the first page. Nine update settings sat beside "Over-the-air updates" instead of under it, because "Fail the build if over-the-air updates are off" came between the switch and its settings | **Done:** three menus (Check-ins, Server and connection, Enrollment on first boot), and the build-fails option moved before the switch. 15 entries on the first page | Menus don't change option names, so no configuration breaks |
| `TRACEGALE_METRICS_CPU` and `TRACEGALE_METRICS_NET` already turned on by themselves when the application had the statistics; turning them off saved a few dozen bytes | **Removed,** after the user chose to | Nothing else depended on being able to turn them off. Before 1.0 is the cheapest time: afterwards a removal needs a deprecation period |
| `TRACEGALE_STACK_SIZE` and `TRACEGALE_THREAD_PRIORITY` were offered without Tracegale's thread (outside team) | **Done:** both depend on `TRACEGALE_AUTOSTART` | Only the thread reads them. Setting them without it now gives Kconfig's warning that the value has no effect |
| `TRACEGALE_CHECKIN_INTERVAL_S` and the two backoff options looked thread-only (outside team) | **Kept visible; help says when they apply** | `tracegale_run_engine()`, new in this release, reads them without the thread. Kconfig can't tell whether an application calls it |
| `transport.h` should say which stack a custom transport runs on without the thread (outside team) | **Already there since rc.19; extended** | It now names the caller of `tracegale_run_engine()` too |
| `TRACEGALE_HOST_MAX_LEN` and `TRACEGALE_THREAD_PRIORITY` had no help | **Done:** help, and a range of 8 to 253 for the host name, DNS's limit | |
| Zephyr's MQTT library as a choice beside Tracegale's own client | **Goes when MQTT moves to the non-blocking connection** | Already decided with the engine: the library's connect blocks |

Kept, with reasons: the transport choice's "None" (a Kconfig choice needs it), `TRACEGALE_BUILD_ID` (toolchains without
`--build-id` need a way out), `TRACEGALE_RESET_REASON_CLEAR` (another library may read the reset cause itself),
`TRACEGALE_CRASH_RAM` (an application can provide its own coredump backend), and the tuning options for updates and logs, each
of which has a case that needs it, written in its help.

## Results

| | Before | After |
|---|---|---|
| Tracegale's own options | 73 | 71 |
| Entries in `firmware/Kconfig`, with the defaults it sets for Zephyr's options (the outside team's 111, in rc.19) | 112 | 110 |
| Entries on the first page of the menu, full product build | 39 | 15 |
| Entries visible in all, same build | 65 | 65, plus three menus |

## Raw data

- `data/2026-12-24-kconfig-cleanup/menu-before.txt` and `menu-after.txt`: the menu as `menuconfig` shows it, with each option's
  name.
- `data/2026-12-24-kconfig-cleanup/options.tsv`: name, type, prompt, then how many source files, Kconfig lines, test files and
  docs pages name it, its defaults and its dependencies, before the cleanup.

## Limits

The count is for one full build on Zephyr v4.5 with QEMU's MPS2 board. Other boards show a few entries more or fewer, such as
the test random number generator's option, which appears only where that generator is on. Kconfig can't hide an option
depending on whether the application calls a function, so the schedule options stay visible in builds that never use them.

## How to repeat

Build any sample with Tracegale on, then run `scripts/kconfig_tree.py <build directory>`. Zephyr writes absolute module paths
into the build's `Kconfig/Kconfig.modules`; to measure another copy of Tracegale with the same build, copy that folder, change
the path in the copy, and pass both swaps, as `OLD=NEW`.
