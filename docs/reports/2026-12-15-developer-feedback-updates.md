# Two developers' feedback on over-the-air updates

**Headline:** Over-the-air updates worked the first time on two developers' boards, an ESP32-S2 on Wi-Fi and an nRF52840 with
a cellular modem, neither of which Tracegale's updates had run on before. Neither team found a defect. Reading the code,
they found two flaws in how a device protects itself. A device that restarts often could stop taking updates for good.
On a link that is usually off, a good image was reverted. Both are fixed, with 16 smaller points, each tested or written
into the guide.

## What was tested

Two outside teams had already added Tracegale to production firmware ([first round](2026-11-23-developer-feedback.md)). On
2026-11-23 and 2026-11-24 each turned updates on, uploaded a new version and rolled it out to one board. They sent back what
they measured and what they found by reading `ota.c` and the guide, in reports they shared with us privately. This
report covers their items about updates: 12 to 19 from the ESP32-S2 team and 25 to 34 from the nRF52840 team.

## The setup

| | ESP32-S2 team | nRF52840 team |
|---|---|---|
| Board | ESP32-S2-MINI-2, Wi-Fi | Production nRF52840 board, SIMCom SIM7600G modem doing TLS and MQTT itself |
| SDK | Zephyr `main` (4.5.99), sysbuild, MCUboot swap using offset, ECDSA P-256 | nRF Connect SDK v3.4.2, sysbuild, MCUboot swap using move, two signing keys |
| Tracegale | 1.0.0-rc.2 over MQTT, `CONFIG_TRACEGALE_AUTOSTART=n`, one check-in every 5 minutes | 1.0.0-rc.2, a custom transport, `CONFIG_TRACEGALE_LINK_UP_AT_BOOT=n`, MCUmgr updates as well |
| Update | 852,119 bytes, offered to installed and confirmed | 243,390 bytes, offered to installed and confirmed |

The fixes were tested on this project's machine (see [The test machine](README.md#the-test-machine)) with Zephyr v4.5.0's
native simulator and its flash simulator, against a fake server and a stand-in for MCUboot. Then every supported Zephyr
version and the end-to-end update test with the real MCUboot ran in `scripts/ci/firmware-check.sh`.

## Results

What the teams measured on their own hardware:

| | ESP32-S2, Wi-Fi, MQTT | nRF52840, LTE modem |
|---|---|---|
| Offer to "downloaded and intact" | 9 min 10 s | 126 s of download, after about 9 s of erase |
| Rate | 1.6 KB/s, about 0.6 s per 996-byte piece | 1.9 KB/s, about 0.5 s per piece |
| Restart to confirmed | 17 s, at the application's first check-in | About 22 s of MCUboot swap, then the next check-in |
| Stack used during the download | Not measured | About 1.4 KB of 4 KB, the modem doing TLS |

What changed, checked here:

| What | Before | After |
|---|---|---|
| The wait after a failed update, on a device that runs 25 s between restarts, with a 100 s wait | Never ends: it counted only unbroken running time | Ends after four restarts (unit test `the_wait_counts_across_restarts`) |
| A new image on a link the application keeps off at boot | Reverted after the trial time, though nothing was wrong | The trial counts from when the application first has the link (unit test `the_trial_waits_for_a_link_that_is_down_at_boot`) |
| Without Tracegale's thread, when a new image's trial starts | At the first `tracegale_check_in()`, possibly never | At boot, as stored state is loaded before `main()` |
| `tracegale_update_pause(true)` during a download | One more piece written after it returned | Nothing written after it returns (unit test `pause`) |
| Another updater rewrote the slot during a download | The download continued on top of it, and ended as `damaged` | It starts over (unit test `a_slot_another_updater_wrote_is_not_continued`); `tracegale_update_abandon()` hands the slot over cleanly |
| Erasing the second slot | All of it before the first byte, about 9 s on the nRF52840 with lower-priority threads starved | 32 KB at a time just ahead of the download, the rest before MCUboot is asked, with a tick for other threads between pages |
| Hashing the running image at boot | In one go at Tracegale's priority | A tick for other threads every 4 KB |
| Progress during a download | Nothing at the default log level | A log line each tenth; a hook for each piece; "Downloading, 40%" on the rollout's page |
| Starting a rollout that matches no device | Started; found later on the rollout's page | The form says so first, with the cohorts that have that hardware, and offers **Start anyway** |

## Points, and what was done

| # | Point | Done |
|---|---|---|
| 12 | Without Tracegale's thread, the trial of a new image starts at the first check-in, so one that never reaches the network is never reverted | `CONFIG_TRACEGALE_LOAD_AT_BOOT`, on with updates: stored state is loaded before `main()`, and the trial starts at boot |
| 13 | Signing setup with the submodule method; which key types the server takes | The guide gives the `sysbuild.conf` lines, and says the server takes ECDSA P-256, Ed25519 and RSA-2048 or 3072 |
| 14 | The download is slow, and nothing says what to expect | "How long an update takes" in the guide: the round trip per piece sets the rate, both teams' figures, what `CONFIG_TRACEGALE_MAX_MESSAGE` changes, and Wi-Fi power saving. Asking for several pieces at once is possible in the protocol but not done yet |
| 15 | No progress during the download | A log line at each tenth, and a percentage on the rollout's page, written about ten times per download |
| 16 | The whole download runs inside one `tracegale_check_in()` | Documented in the header and guide; `CONFIG_TRACEGALE_OTA_BYTES_PER_CHECK_IN` limits one call (unit test `download_over_several_check_ins`) |
| 17 | `tracegale connect` does nothing without the thread, silently; `checkin` is missing | `connect` says so; `checkin` runs one attempt on the shell's thread where its stack is at least 4 KB |
| 18 | A rollout that matches no device can be started | Warned at the form, with the cohort names for that hardware |
| 19 | Stack during a download can't be seen afterwards | The least stack the download had left is in its "downloaded and intact" log line, and `stack free` without the thread now shows the callers' least. It isn't kept through the restart |
| 25 | On a link that's usually off, a good image is reverted | The trial counts from the first `tracegale_link_set(true)` or attempt; the guide says so under "Your own connection" |
| 26 | An application that restarts later must find the moment itself | The guide says to check `update_state` for `TRACEGALE_UPDATE_RESTART_PENDING` |
| 27 | Pause writes one more piece; a slot another updater rewrote is continued | Pause waits for the write in flight, and the piece isn't written; `tracegale_update_abandon()`; a hash of the first piece is stored, and a download starts over if the slot no longer starts with it |
| 28 | The whole slot is erased in one go, stalling the CPU | Erased in steps ahead of the download, with the end stored before anything is written past it; other threads run between pages; the CPU stall per page and `CONFIG_SOC_FLASH_NRF_PARTIAL_ERASE` are under "Limits" |
| 29 | A download in progress is hard to see from the application | `tracegale_update_progress()`, a hook for each piece; `update_offset` reading 0 after a restart is documented |
| 30 | No time or data figures; `MAX_MESSAGE` doubling isn't in `transport.h` | In the guide, and in `transport.h` |
| 31 | The stack table has no row for updates | Added, with the team's figure, labelled as theirs |
| 32 | The revert hook comes once | It comes again every minute while the application puts it off; the guide's example handles both reasons |
| 33 | The wait after a failure never ends on a device that restarts often | The wait is running time added up across restarts, saved every twelfth of it, and each restart counts as one such step |
| 34 | The hash at boot starves low-priority threads | A tick for other threads every 4 KB; documented under "Limits" |
| Notes | Updates on by themselves; the same version is taken; which file to upload on the nRF Connect SDK | The build prints a line when updates are on; both points are in the guide |

## Limits

- The fixes were tested on the native simulator with a stand-in for MCUboot, and end to end with the real MCUboot on an
  emulator. Neither team's hardware has run them yet.
- The erase stall per page is the chip's: spreading the erase lets the application run between pages, but a UART that
  receives during a page's erase on an nRF52 can still lose characters without the partial-erase option.
- The download rate is unchanged. Asking for several pieces before the first reply would raise it; that's future work.
- A restart during the wait after a failure counts as one save interval, not its real length, which a device can't know.
  A device that restarts every few seconds therefore gets through a one-hour wait after about twelve restarts.
- The least stack during a download is logged, not kept through the restart or sent with the outcome.

## Raw data

The two teams' reports, with their logs and measurements, were shared privately and aren't published; the figures quoted
above are theirs. The unit tests are in `firmware/tests/ota/`, in five configurations: Zephyr's
default MCUboot mode, a page-at-a-time erase, overwrite-only with the whole slot erased first, the application's options, and
a download spread over check-ins.

## How to repeat

```text
scripts/ci/setup-zephyr.sh v4.5.0
scripts/ci/firmware-check.sh v4.5.0
```

Or only the update tests, in that workspace:

```sh
west twister -T tracegale/firmware/tests/ota -p native_sim
```

The server's part: `scripts/ci/server-check.sh`, whose database tests include `TestTheUpdatePages` and
`TestADownloadsProgressIsRecordedByTenths`.
