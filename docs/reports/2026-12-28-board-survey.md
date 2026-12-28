# Tracegale on every board Zephyr supports, again

**Headline:** Six weeks and about forty releases after the first survey, Tracegale was built again for all 1,662 board configurations that Zephyr v4.5
supports. **1,642 (98.8%) build with the one line `CONFIG_TRACEGALE=y`, the same as in November,** after the survey found 13 boards that a release
since then had broken, and they were mended the same day. The whole stack builds on the same 123 boards, and is a little smaller. **A new check now
reads the options of every board in two seconds, before each release.**

## What was tested

The same two questions as in [the first survey](2026-11-15-board-survey.md), for every board configuration:

1. **Does the one line build?** `samples/hello` with `CONFIG_TRACEGALE=y`.
2. **Does the whole stack build?** `samples/connect` on every board with a network interface, over its own link: HTTPS, crash reports, metrics,
   logs, and updates where the board has MCUboot.

Building isn't running: see "What it doesn't show".

## The setup

- Tracegale 1.0.0-rc.41 on Zephyr v4.5.1, with `scripts/board-survey.sh`. The boards that failed were built once more with the two fixes that became
  rc.42.
- The test machine in [README.md](README.md). It took six hours at the lowest priority, beside a soak test and other work.

## Results

| | Built | No v1 network | Too small | Errors | Total |
|---|---|---|---|---|---|
| The one line, first at rc.41 | 1,629 | - | 2 | 31 | 1,662 |
| The one line, with the fix | **1,642** | - | 2 | 18 | 1,662 |
| The whole stack, first at rc.41 | 112 | 55 | 18 | 83 | 268 |
| The whole stack, with the fix | **123** | 55 | 18 | 72 | 268 |

Every remaining error has a known cause, and none is a fault in Tracegale: most are boards without a secure random number source turned on in upstream
Zephyr, which Tracegale refuses on purpose. [docs/firmware/boards.md](../firmware/boards.md) lists each board and each cause.

**On the boards built both times, the one line costs 4 bytes more than in November and the whole stack 470 bytes less** (medians, whole images, with
Zephyr v4.5.1 instead of v4.5.0).

**What the survey found:**

1. **13 boards no longer built,** all with Microchip SAM, PIC32CX or SAMA7 chips, since rc.2. Kconfig stopped with "Dependency loop" before anything was
   compiled. Enrollment needs settings storage, and asked for the driver that reads a chip's hardware ID. On those boards Zephyr v4.5 leads from that
   driver, through the EEPROM that holds the board's MAC address, back to settings storage. The driver is now asked for in another place.
2. **A few boards in every check can't find such a fault,** since it only shows on boards whose own files are part of the loop. The new check,
   `scripts/ci/kconfig_loops.py`, reads the options of all boards together. It finds this fault in rc.41, and none in rc.42, on Zephyr v3.7 and v4.1 to v4.5 and on
   five versions of the nRF Connect SDK.
3. **Some image sizes in the first survey were wrong.** For about 80 boards whose build makes a second image, MCUboot or Arm's TF-M, the raw data had that
   image's size instead of the application's; three of them were in the public board list. The tool that writes both now takes the application's own, and has a
   test.

## What it doesn't show

- **Building isn't running.** Most of these boards have never run Tracegale. Runtime is tested on simulators and emulators in every check, and on
  hardware by the maintainers.
- **Two versions of Tracegale.** The boards that built at rc.41 weren't built again with the fix, which only moves one Kconfig line.
- **Upstream Zephyr only,** and one version of it. Vendors' SDKs add drivers that upstream lacks.
- **The new check reads options, and compiles nothing.** Other faults that show only on one vendor's boards still need a survey.

## How to repeat it

```sh
scripts/board-survey.sh v4.5.1                   # every board; about 3 hours on 12 threads that have nothing else to do
scripts/board-survey.sh v4.5.1 --retry-errors    # only those that failed, after a fix
scripts/survey_report.py <workspace>/out <workspace>/zephyr docs/firmware/boards.md docs/reports/data/2026-12-28-board-survey
```

Raw results, every board with its result, cause and size: [data/2026-12-28-board-survey/](data/2026-12-28-board-survey/).
