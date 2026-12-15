# Two developers' feedback on the firmware

**Headline:** Two developers who aren't on the Tracegale team added the public firmware, 1.0.0-rc.2, to their own products and
wrote down what got in their way. One used an ESP32-S2 with Wi-Fi and MQTT; the other an nRF52840 whose SIMCom SIM7600 modem is
a custom transport. They found two defects that would have stopped most users of the Espressif chips or the submodule setup:
`tracegale status` faulted on Espressif chips, and TLS failed on every connection whenever Tracegale's Kconfig was read after
Mbed TLS's. Both were reproduced here, fixed and tested, along with 19 smaller points. Of 21 points, 20 led to a change in
code or documentation; one, a host-side provisioning script, was answered another way.

## What was tested

Whether developers outside the project can add Tracegale to a real product from the public repository and its documentation
alone, and what in the firmware gets in their way. Each developer's report was checked against the code, each claim that
could be reproduced here was, and each point was fixed, documented, or answered below.

## The setup

| | First developer | Second developer |
|---|---|---|
| Board | nRF52840, a SIMCom SIM7600 modem running MQTT over TLS itself | ESP32-S2-MINI-2 (a board derived from `esp32s2_devkitc`), Wi-Fi |
| Zephyr | nRF Connect SDK v3.4.2 (Zephyr v4.4) | Zephyr `main` at 4.5.99, with Mbed TLS 4; newer than Tracegale supports |
| Tracegale | 1.0.0-rc.2, `CONFIG_TRACEGALE_TRANSPORT_CUSTOM` | 1.0.0-rc.2 as a git submodule with `ZEPHYR_EXTRA_MODULES`, `CONFIG_TRACEGALE_TRANSPORT_MQTT` with Zephyr's MQTT library |
| Result | Checks in through the modem | Checks in, with metrics and logs, after two workarounds |

Here, the fixes were checked by building for `esp32s2_devkitc` with Zephyr v4.5.0 and Tracegale as an extra module, as the
second developer did, and by the full local check: unit tests on `native_sim` and QEMU, end-to-end tests over TLS on Zephyr
v3.7, v4.4 and v4.5, and builds on the nRF Connect SDK.

## Results

| What | Before | After |
|---|---|---|
| Where `__tg_build_id_start` sits on `esp32s2_devkitc` | `0x000ca90c` in the developer's image: a flash offset the chip can't read, so the first read faulted | `0x3f000000`, the start of the mapped read-only data; `0x3c060000` on the ESP32-C3. The server reads the same ID from the ELF file as the image holds |
| `CONFIG_MBEDTLS_HEAP_SIZE` on Zephyr v4.5.0, Tracegale as an extra module, heap on | 512: every credential fails to load | The build stops, and says to set 16384, or to leave Mbed TLS on the C library's heap |
| Mbed TLS's heap on `qemu_cortex_m3` and `native_sim`, Tracegale as an extra module | Its own, 512 bytes | The C library's (`CONFIG_MBEDTLS_ENABLE_HEAP` off), as without Tracegale |
| `tracegale commit` with a CA that is whole DER but not a certificate | `provisioned`; TLS then failed at connect | Error 12, and the log says "TLS can't load the CA certificate", with Mbed TLS's code |
| `tracegale_check_in()` on a device that isn't provisioned | Waited for its whole timeout | Returns `-TRACEGALE_ERR_NOT_PROVISIONED` at once (unit test: under 500 ms) |
| `tracegale_check_in()` while an attempt is under way | A second attempt straight after | Waits for the first and returns its result (unit test: one attempt) |
| The private key's echo while provisioning | Shown in full | Stars, after `tracegale hide` (end-to-end test: no piece of a credential in the output) |

The 512-byte heap wasn't only on Zephyr `main`. Zephyr reads each module's Kconfig in module order, and an int symbol takes
the first default whose condition holds. In Tracegale's own test workspaces, Tracegale is the west manifest, so its Kconfig
came first and its 16 KB won. With the submodule method from the setup guide, or with Tracegale listed after Mbed TLS in a
manifest, Zephyr's 512 bytes won, on v4.5.0 too. The first attempt at a fix, a Kconfig `range` to raise a small default, was
dropped: Kconfig clamps the value but warns, and Zephyr treats that warning as an error.

## Points, and what was done

First developer (nRF52840, custom transport):

| # | Point | Done |
|---|---|---|
| 1 | Erasing the device never tells a custom transport, so a modem keeps its credentials | `struct tg_transport` has an optional `erase` function, called by `tracegale_provision_erase()` and `tracegale erase`; tested |
| 2 | No way for the application to ask whether the device is provisioned | `tracegale_provisioned()`, which loads the store first if needed; tested |
| 3 | Which thread and stack the transport runs on isn't documented | In `transport.h` and the guide: Tracegale's thread and `CONFIG_TRACEGALE_STACK_SIZE`, or the caller's without `AUTOSTART` |
| 4 | The shell's `checkin` and `connect` attempt while the application has said its link is down | They refuse, and say why |
| 5 | No release notes for rc.2 in the public repository; `TG_IDENTITY_MAX` grew from 36 to 39 unannounced | The public CHANGELOG has rc.1, rc.2 and the next release, each with a section for custom transports |
| 6 | Tracegale read and cleared the reset cause when it first checked in, which raced the application reading it | Read once early in boot, before `main()`; `tracegale_reset_cause()`, `tracegale_set_reset_cause()` and `CONFIG_TRACEGALE_RESET_REASON_CLEAR`. On Nordic's chips no bit set now means power on |
| 7 | No way to keep one module's logs off the server | `CONFIG_TRACEGALE_LOGS_EXCLUDE`, and Zephyr's run-time filtering on the `tracegale_logs` backend documented; tested |
| 8 | Eight log messages per check-in is fixed in the source | `CONFIG_TRACEGALE_LOGS_MESSAGES_PER_CHECK_IN`, and that a record logged during a check-in goes at the next one, documented |
| 9 | The private key passes through the terminal, into its scroll-back | `tracegale hide`, first in the web app's commands; the page and the guide warn about the clipboard and the shell's history, and point to enrollment |
| 10 | `tracegale status` shows bare numbers | It names the last error and the reset reason |

Second developer (ESP32-S2):

| # | Point | Done |
|---|---|---|
| 1 | `tracegale status` faults: the build ID is read from an unmapped address | On Espressif chips the note is now inside the read-only data, which they map; elsewhere it stays a section of its own. The ELF then has no note section, so the server finds the note through Tracegale's symbols around it. The crash path reads the same symbols, so it's fixed too |
| 2 | Mbed TLS's heap is 512 bytes, so all TLS fails; and turning that heap on changed TLS for the whole application | Mbed TLS stays on the C library's heap unless Zephyr makes that heap missing or small (minimal C library, MMU, user mode on some MPUs); a heap under 12,000 bytes stops the build with what to set |
| 3 | `tracegale commit` accepts credentials TLS can't use | Commit loads them with Mbed TLS, as the connection will, and reports its error; tested end to end |
| 4 | "error 3, detail 22" says too little | errors.md lists the common details; the log says what 22 usually means |
| 5 | `tracegale_check_in()` on an unprovisioned device takes its whole timeout | Returns at once; tested |
| 6 | An on-demand check-in just after an automatic one made two attempts, the second failing | It joins the attempt under way; tested. The guide has "Checking in only when asked" for `AUTOSTART=n` |
| 7 | The first attempt at boot, before the network is up, logs a warning | Info level until the first connection after a start |
| 8 | Updates turn on by themselves, and sysbuild doesn't see a submodule | "What the one line changes in your build" in the guide says both |
| 9 | Crash reports were on for Xtensa, whose dumps the server can't decode | On by default only on Cortex-M and RISC-V, where they're tested; the guide says why |
| 10 | No RAM guidance for Wi-Fi chips | The boards list shows RAM for Espressif chips (data and code in RAM, which share the memory); the guide says Tracegale's replies fit `CONFIG_MBEDTLS_SSL_IN_CONTENT_LEN=4096` with its defaults |
| 11 | Suggests a host-side script that hides the key | Not added: `tracegale hide` keeps the key off the screen with no extra tool, and enrollment avoids typing a key at all |

## Limits

- Neither fix has run on an ESP32-S2 here; there's none on hand. The build ID fix was checked in the linked image: the
  symbols' addresses and the note's bytes. The developer is asked to confirm it on the board.
- Zephyr `main` isn't supported, and isn't in CI; the heap fault was reproduced on v4.5.0 instead, where it happens too.
- `tracegale hide` keeps the key off the terminal's screen, but the lines still enter the shell's history, in RAM until the
  device restarts, and stay in whatever they were copied from.
- Crash reports on Xtensa can still be turned on; the server keeps such a dump but can't decode its backtrace.

## Raw data

- The build ID, Zephyr v4.5.0, `samples/connect` with Wi-Fi, after the fix: on `esp32s2_devkitc`, `__tg_build_id_start` at
  `0x3f000000` and `__tg_build_id_end` at `0x3f000024`, 36 bytes, at the start of `.flash.rodata`; on `esp32c3_devkitm`,
  `0x3c060000` to `0x3c060024`. The server's reader gave `7b2d1867…` and `dce956fb…` from the two ELF files, the second
  matching the bytes at `0x3c060010` in the image.
- A first fix, a section of its own placed where Espressif chips map read-only data, worked on the ESP32-S2 but not the
  ESP32-C3, whose image tool refused it: "Segment loaded at 0x3c069570 lands in same 64 KB flash mapping as segment loaded at
  0x3c060000". The full local check caught it, in its ESP32-C3 build.
- The heap, Zephyr v4.5.0, `samples/connect`, Tracegale as `ZEPHYR_EXTRA_MODULES`, before the fix:
  `CONFIG_MBEDTLS_ENABLE_HEAP=y`, `CONFIG_MBEDTLS_HEAP_SIZE=512`. After: `native_sim` and `qemu_cortex_m3` with the heap off
  (`qemu_cortex_m3`: `CONFIG_COMMON_LIBC_MALLOC_ARENA_SIZE=-1`); with `CONFIG_MBEDTLS_ENABLE_HEAP=y` forced, the build stops
  with "Mbed TLS's heap is 512 bytes, too small to load TLS credentials".
- Unit tests on `native_sim`, Zephyr v4.5.0: 198 of 198 passed, among them `link.a_device_not_provisioned_is_told_at_once`,
  `link.an_attempt_under_way_is_joined`, `link.erase_removes_the_links_own_credentials` and
  `logs.excluded_modules_stay_on_the_device`.
- The full local check: see the commit that adds this report.

## How to repeat

- Build ID: `west build -b esp32s2_devkitc/esp32s2 samples/hello -- -DCONFIG_TRACEGALE=y -DZEPHYR_EXTRA_MODULES=<tracegale>`,
  then `xtensa-espressif_esp32s2_zephyr-elf-nm build/zephyr/zephyr.elf | grep tg_build_id`. Before the fix the address is
  below `0x3f000000`.
- Heap: build `samples/connect` for `qemu_cortex_m3` the same way, with `-DCONFIG_MBEDTLS_ENABLE_HEAP=y`, and read
  `CONFIG_MBEDTLS_HEAP_SIZE` in `build/zephyr/.config`.
- The rest: `scripts/ci/firmware-check.sh v4.5.0`, in a workspace made by `scripts/ci/setup-zephyr.sh v4.5.0`.
