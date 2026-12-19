# Feedback from a cellular Teensy 4.1 product

**Headline:** On a Teensy 4.1 with an LTE modem, one board installed eight updates in a row without help. The team behind it
needed two things before they could ship: encrypted images, and an end to a watchdog reset that left a board dead until its power
was cut. Both are done, with 13 smaller points, each fixed or written into the guide.

## What was tested

An outside team added Tracegale to a product and sent back what they measured and found, in a report dated 16 December 2026. They
started on 1.0.0-rc.3 and had moved to rc.5. We checked each point against the code, changed the code or the guide, and tested the
changes here, on emulators. The team hasn't run the changes yet.

## The setup

| | The team's |
|---|---|
| Board | Teensy 4.1 (NXP i.MX RT1062), console on USB |
| Link | SIMCom SIM7600 LTE modem on a 115,200 baud UART without flow control. The modem does TLS; the transport is their own, over MQTT |
| SDK | Zephyr `main` (4.4.0 and 10,048 commits), sysbuild, MCUboot swap using offset |
| Tracegale | 1.0.0-rc.5, `CONFIG_TRACEGALE_AUTOSTART=n`, enrollment with a built-in token |

Ours is [the test machine](README.md#the-test-machine): Zephyr's native simulator for the unit tests, and an emulated Arm board with
the real MCUboot for whole updates.

## Results

What the team measured, downloading the first 120 KB of an image again and again over LTE:

| Piece size | Requests at once | Complete runs | Time | UART overruns |
|---|---|---|---|---|
| 1 KB | 1 | 5 | 88 to 90 s | None |
| 1 KB | 4 | 6 | 60 to 72 s | 12, in 5 of the 6 runs |
| 1 KB | 1 | 8 | 87 to 95 s | None |
| 4 KB | 1 | 10 | 31 to 34 s | None |

The first two rows are one session, the last two another.

What changed, checked here:

| What | Before | After |
|---|---|---|
| An encrypted image | Refused by the server; updates off in the build | Downloaded, installed, confirmed, recognised as running, rolled back when it can't reach the server, and refused by MCUboot with a wrong signature, all through the real MCUboot |
| Flash erased in a row at the end of a download | The rest of the slot: about 440 pages and 20 s on their board | The pages that hold the last 4 KB of the slot |
| A connection lost while sending metrics or logs | The update wasn't asked for until a later check-in | It's asked for in the same one (unit test `a_lost_report_does_not_hold_back_an_update`) |
| A call through a null pointer | Titled with an unrelated function | "a null pointer called from" its caller, on a real crash from emulated hardware |
| A product's build whose updates are off | Succeeds with a warning | Fails, with `CONFIG_TRACEGALE_OTA_REQUIRED=y` |

The changes cost 112 to 168 bytes of flash in a build with updates, depending on the Zephyr version, and no more RAM there. They
passed the checks on every supported version: Zephyr v4.5, v4.4 and v3.7, and nRF Connect SDK v3.4, v3.3 and v2.9.

## Points, and what was done

| # | Point | Done |
|---|---|---|
| 1 | Encrypted images are refused, which blocks the team's releases | They work. The device recognises the running image by its header and signature records, which MCUboot copies unchanged. The server checks the version and signature, and shows "Encrypted" |
| 2 | Updates can be turned off with only a warning | `CONFIG_TRACEGALE_OTA_REQUIRED`, recommended for products in the guide |
| 3 | A planned restart shows as "CPU lockup" on the i.MX RT1062 | Shown as a software reset on NXP chips with one flag for both. A real lockup then also shows as one, unless a crash report came with it |
| 4 | One dropped connection ends the whole check-in | Lost metrics and logs don't stop the update check. A lost crash upload still does, because an update restarts the device and the crash could be lost. `transport.h` says when `exchange()` may try again, and which repeats count twice |
| 5 | `LOG_PANIC()` can hang on a USB console | Before a planned restart, the log gets at most half a second. After a crash, `CONFIG_TRACEGALE_CRASH_REBOOT_LOG` is off on USB consoles. We didn't reproduce the hang either |
| 6 | The modem can't check the server's host name | A chain check alone isn't enough, since the same authority signs every device's certificate. The guide says so, how to test whether the modem refuses a device's certificate, and what to do if it doesn't |
| 7 | Enrolling and checking in look the same to the caller | `checkins_answered` in `tracegale_get_status()` |
| 8 | Logs are sent at info level by default | The setup steps and the in-app guide now say to read your log lines first. The default stays |
| 9 | The first Tracegale image has no trial | "Moving from another updater" in the guide, with code for a trial |
| 10 | Versions are hard to match | Solved in rc.5, as the team says |
| 11 | Erasing the rest of the slot can trip the watchdog | Only the slot's end is erased. The guide warns about kernel time during erases |
| 12 | Larger pieces helped more than several requests at once | Their figures and advice are in "How long an update takes", with the largest piece the server sends, 4,096 bytes |
| Smaller | A null pointer call is titled with an unrelated function | Fixed |
| Smaller | Two `set-value failure` errors at every start | Fixed |
| Smaller | Notes on the SIM7600 | In the guide, under "Your own connection" |
| Smaller | How to upload a release to a hosted server | In the server's guide; CI has a script since rc.5 |

**Changed in 1.0.0-rc.8:** two of these went further than they should have, and were taken back. Point 5's setting,
`CONFIG_TRACEGALE_CRASH_REBOOT_LOG`, is gone: the behaviour on USB consoles stays, without a choice nobody needed. The SIM7600 notes
left the guide, since they're about one modem, and some were guesses.

## Follow-up: deploying from CI, 19 December

The team brought the report up to date for 1.0.0-rc.11 and added what they found setting up
[deploys from CI](../firmware/ci.md): set up in an afternoon, and the first deploy from their own runner reached the bench at once.
Done in 1.0.0-rc.13:

| Point | Done |
|---|---|
| A login gate in front of the server stopped the script with `KeyError: 'release'` | The script says "the server answered with a web page, not Tracegale's API", and names login gates. The CI guide and the API reference say to let requests with an `Authorization` header through |
| A deploy token can't upload symbol files | It can, so CI's builds have their crashes decoded with nothing done by hand. `actions/deploy` has an `elf` input. An upload never replaces a file already there, so a leaked token can't swap one |
| The guide uses port 8444 | It says any address that reaches the admin API will do, such as port 443 behind a reverse proxy |
| Tracegale as a git submodule | The guide shows `uses: ./modules/tracegale/actions/deploy`, which matches the firmware's version by itself |
| Point 8 again: logs at info level | Already in the setup steps since rc.7. The default stays |
| Notes on the SIM7600 | Still left out, as in rc.8, until notes on a second modem make a page of them worth having |

Two changes came from the person running the server while this was done: every release, rollout, symbol file and signing key now shows
whether it came from the web app, an account's API token or a deploy token (`Web`, `API` or `CI`, with the name), and the Updates page
lists one thing at a time, ten to a page, with rollouts a newer one has overtaken marked as such and ended with one button. Their
fleet had 28 rollouts "running", most of them overtaken.

## Limits

- The team's board hasn't run any of this yet. Encrypted updates were tested on an emulated Cortex-M3 with ECDSA P-256 for both
  signing and encryption, and swap using offset; on other keys and modes, only in unit tests or not at all.
- The watchdog reset was not reproduced here: the emulator's erases don't hold up interrupts. The test is that the pages in question
  are no longer erased.
- An encrypted image programmed over a cable isn't recognised, so the same image in a rollout is installed once more.
- The trial code for the first image is an example. It was compiled, not run.

## Raw data

The team's report is the source of the figures above marked as theirs. The unit tests are in `firmware/tests/ota/` and
`firmware/tests/core/`, and the update test in `firmware/tests/e2e/run_ota.py`.

## How to repeat

```text
scripts/ci/setup-zephyr.sh v4.5.0
scripts/ci/firmware-check.sh v4.5.0
scripts/ci/server-check.sh
```

The first two run the firmware's tests, with encrypted updates through the real MCUboot. The last runs the server's. The null
pointer crash through the whole server is in `server/test/e2e_compose.py`.
