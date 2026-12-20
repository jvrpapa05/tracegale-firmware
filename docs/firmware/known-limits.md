# Known limits
<!-- icon: lucide/triangle-alert -->
<!-- summary: What Tracegale doesn't do yet, and what to do meanwhile. -->

What Tracegale doesn't do yet, or hasn't been proven to do. Each limit says what to do meanwhile. This page is updated with
every release; the [release notes](../../CHANGELOG.md) say what changed.

## Tested on real hardware, but not all of it

The automated tests run on Zephyr's simulator and on emulated Arm and RISC-V boards, with the real MCUboot. Outside teams
have run Tracegale on an nRF52840 with a cellular modem and an ESP32-S2 on Wi-Fi, with an update on each, and a Teensy 4.1
on LTE. Not yet tried on real hardware:

- An update that's rolled back, a power cut during an update, or an image signed with the wrong key. All three pass on an
  emulated board.
- Enrollment.
- Crash capture surviving a reset with MCUboot on a real chip, and a power cut while a crash is being saved.
- Zephyr's own cellular driver with PPP; cellular has run only through a modem that does TLS itself.
- Zephyr v3.7 on its own TCP stack.

**Meanwhile:** try updates on a few devices in a test cohort before the fleet; that's what cohorts are for.

## Devices

- **Links:** Ethernet, Wi-Fi and cellular. Thread, IEEE 802.15.4, Bluetooth and serial aren't supported.
- **The nRF91 series can't enroll:** its modem can't take new credentials while connected. Give each device its credentials
  when it's made instead.
- **Crash decoding** covers Arm Cortex-M and RISC-V. Xtensa (the original ESP32 and the ESP32-S3) needs Espressif's GDB, which
  the decoder doesn't have yet; the crash still arrives, undecoded. On Zephyr v3.7, backtraces show only a frame or two.
- **A crash dump holds the crashing thread's stack,** which can hold secrets; there's no way yet to leave memory out.
- **Several crashes while offline:** only the first and the newest are kept.
- **Logs** waiting on the device are lost at a restart, including those just before a crash.
- **Keys are kept in plain flash** unless the chip encrypts it. One device's key exposes only that device.
- **Without a transport,** nothing is kept: crash capture, metrics and logs need a link.
- **Only the application's image is updated.** A separate network core isn't. MCUboot's direct-XIP, RAM-load and single-slot
  modes turn updates off.
- **Downloads** go about 1.6 to 1.9 KB/s on Wi-Fi and LTE, as measured by the outside teams: a 300 KB image takes about three
  minutes.
- **Boards without a random number driver** in upstream Zephyr (57 in the [board survey](boards.md)) won't build TLS: enable
  the chip's generator, use the vendor's SDK, or provide a driver.

## Updates

- **A bad release is fixed with a newer one.** Devices refuse older versions, and ending a rollout brings nothing back.
- **Nothing stops a failing rollout by itself.** Its page shows the failures; pause or end it. Each device protects itself by
  rolling back.
- **Rollback protection is in software:** Tracegale refuses a lower version before writing it. MCUboot's hardware counters are
  the application's to set up.

## The server

- **One machine:** no separate database host or second server yet. One machine of 2 cores and 2 GB handles 100,000 devices
  ([server sizes](../server/README.md#what-machine-it-needs)).
- **One-click updates wait for published images.** Until then, upgrade with `upgrade.sh`, which backs up first.
- **Alerts:** the overview marks a full disk or a missed backup, and every measurement is there for Prometheus, but Tracegale
  sends no email or message itself.
- **Backups stay on the server's own disk.** Copy them somewhere else; [Back up](../server/README.md#back-up) says how.
- **A revoked device can still connect to the MQTT broker,** though the server refuses everything it sends, until the
  broker's keepalive ends the connection.
- **Device certificates can't be rotated remotely.** If a device's key leaks, revoke the device and provision it again.
- **Symbol files have no total limit.** Delete those of builds no device runs any more.
- **Metrics:** a counter can be counted twice when a reply is lost, and fleet figures go in the hour a report arrived.
- **Secrets are files on Docker volumes,** protected by permissions. Someone with root on the host can read them; backups hold
  them encrypted.
