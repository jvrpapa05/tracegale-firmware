# Known limits
<!-- icon: lucide/triangle-alert -->
<!-- summary: What Tracegale doesn't do yet, and what to do meanwhile. -->

What Tracegale doesn't do yet, or hasn't been proven to do. Each limit says what to do meanwhile. This page is updated with
every release; the [release notes](../../CHANGELOG.md) say what changed.

## Tested on real hardware, but not all of it

The automated tests run on Zephyr's simulator and on emulated Arm and RISC-V boards, with the real MCUboot. Outside teams
have run Tracegale on their own products, over Wi-Fi and cellular links, with updates. Not yet tried on real hardware:

- An update that's rolled back, a power cut while an update is being installed, or an image signed with the wrong key. All
  three pass on an emulated board. A power cut during the download has been tried: it went on where it had stopped.
- Crash capture surviving a reset with MCUboot on a real chip, and a power cut while a crash is being saved.
- Zephyr's own cellular driver with PPP. In every release's check it runs through a [simulated modem](../reports/2026-12-25-bad-networks.md);
  real cellular links have been used only with a modem that does TLS itself.
- Zephyr v3.7 on its own TCP stack.

**Meanwhile:** try updates on a few devices in a test cohort before the fleet; that's what cohorts are for.

## Devices

- **Links:** Ethernet, Wi-Fi and cellular. Thread, IEEE 802.15.4, Bluetooth and serial aren't supported.
- **nRF91 enrollment isn't yet run on a real modem:** it's built for the nRF9151 DK and tested against a stand-in modem. Each
  change to the modem's credentials takes LTE offline for a moment, which costs a new attach.
- **Crash decoding** covers Arm Cortex-M, RISC-V and Xtensa (the ESP32, ESP32-S2 and ESP32-S3). On Xtensa it's tested on
  emulated ESP32 and ESP32-S3 chips with Zephyr v4.5; Espressif's emulator has no ESP32-S2, whose dumps have the same layout,
  and Zephyr v4.4 and v3.7 write the same layout but aren't run. An inlined
  function there shows its name but not the line it was called from. On Zephyr v3.7, Cortex-M and RISC-V backtraces show
  only a frame or two.
- **A crash dump holds the crashing thread's stack,** which can hold secrets; there's no way yet to leave memory out.
- **Several crashes while offline:** only the first and the newest are kept.
- **Logs** waiting on the device are kept through a crash or reset, but not through a power cut, or on a chip or bootloader
  that clears RAM at a reset.
- **Without Zephyr,** the firmware is tested on Linux and on an emulated Cortex-M4, not on a real chip, and no port to another RTOS comes with
  it. [What you write yourself](without-zephyr.md#the-functions-to-write) includes crash capture.
- **Keys are kept in plain flash** unless the chip encrypts it, so turn on its readout protection. One device's key exposes only that device.
- **Without a transport,** nothing is kept: crash capture, metrics and logs need a link.
- **Only the application's image is updated.** A separate network core isn't. MCUboot's direct-XIP, RAM-load and single-slot
  modes turn updates off.
- **Downloads** go about 1.6 to 1.9 KB/s on Wi-Fi and LTE, as measured by the outside teams: a 300 KB image takes about three
  minutes.
- **Boards without a random number driver** in upstream Zephyr (57 in the [board survey](boards.md)) won't build TLS: enable
  the chip's generator, use the vendor's SDK, or provide a driver.

## Updates

- **A first encrypted update can be fatal if the power goes in its last moment.** MCUboot up to 2.5.2, with swap using offset, then never starts
  the device again. The [correction](README.md#encrypted-images) is one line, and has to be in the bootloader before the device leaves.
- **A bad release is fixed with a newer one.** Devices refuse older versions, and ending a rollout brings nothing back.
- **A failing rollout pauses itself, but isn't ended or undone.** It pauses after as many failed devices as you set when you
  started it, 5 unless you change it; the API and the CI action never pause by themselves unless asked. Each device protects
  itself by rolling back.
- **Rollback protection is in software:** Tracegale refuses a lower version before writing it. MCUboot's hardware counters are
  the application's to set up.

## The server

- **One machine:** no separate database host or second server yet. One machine of 2 cores and 2 GB handles 100,000 devices
  ([server sizes](../server/README.md#what-machine-it-needs)).
- **The MQTT broker uses one processor core,** so a fleet of more than about 50,000 devices is back from an outage sooner over HTTPS. Day to day it
  has plenty of room: [how far one server goes](../server/scale.md).
- **Alerts go by email only.** For anything else, such as a chat, let Prometheus read the server's measurements.
- **Backups stay on the server's own disk until you say where else.** [Back up, and keep a copy elsewhere](../../server/internal/admin/help/15-backups.md) has the steps.
- **A device added by hand before 1.0.0-rc.18 isn't on the MQTT broker's revocation list** when it's revoked: its certificate
  wasn't kept. The server still refuses everything it sends. Devices added since, enrolled devices and enrollment keys are.
- **Device certificates can't be rotated remotely.** If a device's key leaks, revoke the device and provision it again.
- **Symbol files have no total limit.** Delete those of builds no device runs any more.
- **An API token can be made without an end,** and those from before 1.0.0-rc.40 have none. Revoke those you don't use.
- **Metrics:** a counter can be counted twice when a reply is lost, and fleet figures go in the hour a report arrived.
- **Secrets are files on Docker volumes,** protected by permissions. Someone with root on the host can read them; backups hold
  them encrypted.
