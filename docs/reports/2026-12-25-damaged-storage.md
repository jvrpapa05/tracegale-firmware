# Damaged storage, full storage, and power cuts in the middle of a swap

**Headline:** more than 1,200 devices with damaged flash all started, and each that was asked could be provisioned again. The power went 534
times in the middle of a swap of two images, and the board came up every time. On the way, the tests found a fault that could take away the
image a device goes back to. It's fixed in 1.0.0-rc.30.

## Why

A value in flash that crashes the firmware at start would end a device: it would crash at every start, with nobody near to help. So
whatever a fault leaves there, the device has to come up.

> **Corrected on 1 January 2027:** cuts at random missed one moment that matters. With encrypted images, a cut at the swap's last sector can leave a board that
> [doesn't start](2027-01-01-cut-at-the-last-sector.md), and there's a correction for it.

## What was tested

| Test | How | Rounds | Result |
|---|---|---|---|
| **Damaged flash** | A provisioned device's storage gets a bit turned over, up to 300 random bytes, a piece missing, or 100 bits turned over. Then the device starts, and every fourth is erased and provisioned again | 1,264 | Every one started, and tried its server or waited to be provisioned. All 316 provisioned again checked in |
| **Damaged records of an update** | The same to what the firmware notes about updates: with none, one half downloaded, one waiting for its restart, or an image on trial | 300 in each of 7 builds | Every device started, and took the next update |
| **Full storage** | The application fills the storage that it shares with Tracegale, before an update, and at each of seven points of one | 8 in each of 8 builds | The device goes on. The update comes through once there's room |
| **Power cuts in a swap** | MCUboot swaps two images, and the power goes at a random moment, up to four times in a row | 420 swaps, with 534 cuts in the middle of one | The board always started one of the two images |

## The fault it found

An image that another updater installed on trial, or one whose record is damaged, wasn't known to Tracegale as on trial. If the first
check-in then found an update, Tracegale downloaded it into the second slot, **over the image to go back to**. In MCUboot's default mode,
swap using offset, MCUboot then didn't even start the update: during a trial, a new image belongs at another place in the slot.

It took the real MCUboot to show it end to end: with rc.29, the device downloaded all 283,023 bytes, and reported that the bootloader didn't
start the image. Now Tracegale looks after any image on trial. It touches the slot only once that image is kept, and
[the guide](../firmware/README.md#moving-from-another-updater) needs no code for it any more.

## What it doesn't show

- The flash is simulated. A real chip can fail in more ways, such as a page that can't be erased, which other tests cover.
- The power cuts stop an emulator. Voltage that sinks slowly can make real flash write nonsense.
- The bootloader itself can be damaged, and nothing here protects it.

## Setup

Damaged flash: the firmware in Zephyr's simulator, `native_sim`, against the specification's test server. Records and full storage: the
firmware's own tests, with Zephyr's NVS on simulated flash, in every mode of MCUboot that Tracegale supports. Power cuts: QEMU's
`mps2-an385` (Arm Cortex-M3) with the real MCUboot, in swap using offset and swap using move, on flash that takes 2 ms to erase a page. A
cut counts only if the first slot then held neither image whole. Zephyr v4.5.0, on [the usual machine](README.md#the-test-machine).

## How to repeat it

`firmware/tests/e2e/run_e2e.py` damages a device's flash in 24 ways, and `firmware/tests/e2e/run_ota.py` cuts the power in 12 swaps. The rest
is in `firmware/tests/ota`. All of it is in every release's check.
