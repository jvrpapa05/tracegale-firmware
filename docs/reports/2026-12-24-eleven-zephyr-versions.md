# One firmware, eleven versions of Zephyr

**Headline:** the same Tracegale firmware now passes its full check on eleven versions: Zephyr v3.7 (LTS) and v4.1 to v4.5, and
the nRF Connect SDK v2.9, v3.0, v3.1, v3.3 and v3.4. On each, a device connects to a real TLS server, refuses a wrong one,
survives a restart and forgets what it's told to forget. Five of the eleven are new in 1.0.0-rc.25. Their unit tests had passed
at once, but the end-to-end tests failed on all five at first, which is why a version counts as supported only after both.

## What was tested

Tracegale's full check, which must pass before each release, ran over all eleven versions. On each one:

- **Unit tests**, with Zephyr's own test runner, on a simulator and on emulated Arm and RISC-V boards.
- **End to end on the simulator:** nine checks of a device against a TLS server that accepts nothing but the protocol. It waits
  to be provisioned, refuses a bad credential, backs off when nobody answers, connects, reconnects after a restart, refuses a
  server with the wrong certificate, and erases its credentials.
- **End to end on an emulated board,** on Zephyr v4.1 and later: a Cortex-M3 with 64 KB of RAM and Zephyr's own TCP stack
  connects, crashes on purpose, restarts and delivers the crash. Zephyr v3.7's TLS library doesn't fit in that RAM.
- **Builds for real boards**, with and without MCUboot, and Tracegale's size on them.

On the nRF Connect SDK, the emulated board's unit tests run, and Nordic's boards are built with the SDK's own build system and
bootloader; the emulated board's end-to-end test isn't run there, since the SDK's Zephyr is close to an upstream release.

## The setup

- The test machine in [README.md](README.md). Other work, such as building test servers, ran on it at the same time.
- Tracegale 1.0.0-rc.25: the code released as it, checked before its release commit.
- Each version in a workspace of its own, with the Zephyr SDK that version asks for, fetched from its manifest in `ci/manifests/`.

## Results

| Version | Unit tests, all passed | End to end, simulator | End to end, 64 KB board | Boards built with their bootloader |
|---|---|---|---|---|
| Zephyr v4.5.0 | 767 | 9 of 9 | Passed, using 64,512 of 65,536 bytes | 4 |
| Zephyr v4.4.2 | 766 | 9 of 9 | Passed, using 63,328 of 65,536 bytes | 4 |
| Zephyr v4.3.2 | 766 | 9 of 9 | Passed, using 64,064 of 65,536 bytes | 4 |
| Zephyr v4.2.2 | 766 | 9 of 9 | Passed, using 63,528 of 65,536 bytes | 4 |
| Zephyr v4.1.0 | 766 | 9 of 9 | Passed, using 63,032 of 65,536 bytes | 4 |
| Zephyr v3.7.2 | 766 | 9 of 9 | Not run | 4 |
| nRF Connect SDK v3.4.2 | 646 | 9 of 9 | Not run | 3 |
| nRF Connect SDK v3.3.5 | 646 | 9 of 9 | Not run | 3 |
| nRF Connect SDK v3.1.1 | 646 | 9 of 9 | Not run | 3 |
| nRF Connect SDK v3.0.2 | 646 | 9 of 9 | Not run | 3 |
| nRF Connect SDK v2.9.3 | 314 | 9 of 9 | Not run | 3 |

The SDK's runs have fewer unit tests because they leave out the emulated RISC-V board. On SDK v2.9 the unit tests of updates are left out
as well: that series adds a bootloader of its own to the simulator's build, which doesn't fit there. Its real boards are built with
updates, and the same code is unit-tested on the ten others.

The whole check, with the server's tests after the firmware's, took 2 hours 24 minutes.

### What failed at first, and why

The first run over all eleven passed on five versions and failed on six: the five new ones, and v4.5.

| Where | What happened | Cause | Now |
|---|---|---|---|
| Zephyr v4.1, SDK v3.0 | The simulator's build stopped | Zephyr renamed two of the simulator's options in v4.2. The check used the new names on every v4 | It looks at what that Zephyr offers |
| Zephyr v4.2, SDK v3.1 | The simulator's build stopped | There, the simulator's network needs a system heap, which later versions give it | The test's settings give one |
| Zephyr v4.3 | The emulated board never answered its first command | The emulated serial port loses what arrives just after it starts | The test waits a second first |
| Zephyr v4.1, v4.2 and v4.3 | The emulated board's every TLS handshake failed | Mbed TLS 3.6 needs more memory for a handshake than Mbed TLS 4: 12,000 bytes failed, and 14,000 worked | The test gives it 14,000, and **a product's build now warns below that** |
| Zephyr v4.5 | The emulated board's image was 48 bytes too big for its RAM | It had been within a few bytes of the limit, and this release added about 50 | Three of Zephyr's network threads have smaller stacks, set from what they used, which freed 1 KB |

Only the fourth could have reached a product. A developer on Zephyr v3.7 or v4.1 to v4.3 who set Mbed TLS's heap by hand to
between 12,000 and 13,999 bytes got a build that never connected, with nothing said at build time. Tracegale's own setting is
16 KB, so nobody who left it alone was affected.

## Raw data

[data/2026-12-24-eleven-zephyr-versions/](data/2026-12-24-eleven-zephyr-versions/): each version's results from the first run
(`first-run.txt`) and the last (`last-run.txt`), taken from logs of tens of thousands of lines by `summary.py`, which is there
too.

## What it doesn't show

- **No real boards.** Every device here is simulated or emulated. Builds for real boards were compiled, not run.
- **Zephyr v4.0 isn't checked** or claimed. The SDK v3.0 uses a Zephyr close to it.
- **The TLS memory figure is for one setup:** a P-256 key, one server certificate and Mbed TLS's usual record sizes. Longer
  certificate chains need more, and smaller records less, which is why the build warns rather than stops.
- **On Zephyr v4.1, the test's crash arrives cut short.** That version's crash records are larger than the 1,536 bytes this test
  image keeps for one. The device says so, and the server marks it.
- **Updates and RISC-V, end to end, on the newest Zephyr only.** The test that updates an emulated board through a real
  bootloader, and the emulated RISC-V board's run, are part of v4.5's check alone. The other versions run their unit tests.

## How to repeat it

On Ubuntu, from the firmware's repository, for one version at a time:

```sh
scripts/ci/setup-zephyr.sh v4.2.2       # fetches it, 1 to 3 GB
scripts/ci/firmware-check.sh v4.2.2

scripts/ci/setup-zephyr.sh ncs-v3.4.2   # an nRF Connect SDK version
scripts/ci/ncs-check.sh ncs-v3.4.2
```

Each takes about ten minutes once it's fetched. The versions are in `ci/manifests/`.
