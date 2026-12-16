# Feedback from a port to Arduino

**Headline:** An outside team wrote the device side again for a Teensy 4.1 without Zephyr, working from the protocol document alone.
Their port works in simulation. They found six gaps in what we give people who write their own device code, and all six are closed.
A portable C core, their largest wish, waits until after 1.0.

## What was tested

The team built an Arduino library that enrolls, checks in, and downloads, tests and confirms updates, and sent a report dated
16 December 2026, based on 1.0.0-rc.7. We checked each point against the code before deciding on it, and tested the changes with our
own firmware.

## The setup

| | The team's |
|---|---|
| Board | Teensy 4.1 (NXP i.MX RT1062), MCUboot with swap using offset, ECDSA P-256. No Zephyr and no RTOS |
| Link | SIMCom SIM7600 LTE modem, shared with the sketch; the modem does TLS, over MQTT |
| Reused | `wire.c`, `der.c`, `sha256.c`, `identity.c` and `tracegale_wire.py` |
| Written again | About 540 lines: enrollment, stored state, the update sequence and retries |
| Tested | 17 tests with the library on a PC, and 3 with the Teensy build in an emulator, against a simulated modem |

Ours is [the test machine](README.md#the-test-machine), with Zephyr v4.5: the native simulator for enrollment, and an emulated Arm
board with the real MCUboot for updates.

## Results

The test server, `tools/wire/spec_server.py`, can now hold a whole conversation, and misbehave on request. What it was checked with:

| Check | Result |
|---|---|
| A scripted device enrolls, connects with the certificate it was given, downloads an image and reports it installed | Passed |
| Approval: asked to wait twice, then given a certificate | Passed |
| A known serial with a new key waits, then keeps its device ID | Passed |
| Requests it must refuse, such as a key that isn't on the curve | Refused, with the documented errors |
| **Real firmware** enrolls with it after an approval, and checks in as itself | Passed |
| **Real firmware**, when the connection drops during a download | Continued where it stopped |
| **Real firmware**, when one piece is damaged | Reported `damaged`, and kept its old image |

## Points, and what was decided

| # | Point | Decision |
|---|---|---|
| 1 | The update, enrollment and storage logic needs Zephyr | **Later, after 1.0.** It's a good idea, and could open Tracegale to other platforms. But it means restructuring the code that keeps devices from being bricked, so it isn't for a release candidate. If it's done, the update sequence comes first |
| 2 | Every upload over USB erases the key, so a person approves the board again | **Later.** A setting that accepts new keys would weaken the rule that keeps a leaked token from taking over a device. First worth trying: keep the key where an upload doesn't erase it |
| 3 | No ready-made way to test a conversation that includes enrollment | **Done.** Enrollment and four faults in the test server, `make_creds.py` for its credentials, three more test vectors, and "Check your own device code" in the protocol document |
| 4 | `identity.c` needs Zephyr by accident | **Done.** It has a header of its own, and a check builds all four portable files without Zephyr |
| 5 | Error 14 and the update outcomes are missing from `wire.h` | **Done.** The build fails if they ever differ from the public ones |
| 6 | The protocol document doesn't give the largest image piece | **Done.** 4,096 bytes, and `chunk_max` is only for uploads |
| 7 | "Don't retry until the next boot" doesn't suit devices that never restart | **Done. The document was wrong:** our own firmware has always tried again, waiting up to an hour. The document now says so |
| 8 | `tracegale.conf` is in Kconfig format only | **No to more formats,** since theirs reads it already. Its names and one-line format are now documented and stable through 1.x, and a test holds us to it |
| Ideas | Crash reports without Zephyr, and an official Arduino library | **Later.** Both build on the portable core |

## Limits

- The team's port hasn't run on a board, with a real modem or against a real Tracegale server yet. They'll report when it has.
- We haven't seen or run their library.
- Our firmware checks ran on a simulator and an emulator. The `abort` and `busy` faults were checked only with the scripted device.
- The test server follows the protocol document, but it isn't the product's server: it has no accounts, projects or rate limits.

## Raw data

The figures in "The setup" are the team's, from their report. The scripted checks are in `tools/wire/test_spec_server.py`, and the
update checks in `firmware/tests/e2e/run_ota.py`.

## How to repeat

```sh
python3 -m unittest discover --start-directory tools/wire
scripts/ci/setup-zephyr.sh v4.5.0
scripts/ci/firmware-check.sh v4.5.0
scripts/ci/fuzz-firmware.sh
```

The last one also builds the portable files without Zephyr.
