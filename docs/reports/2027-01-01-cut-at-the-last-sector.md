# A power cut at the swap's last sector can leave a board dead

**Headline:** with MCUboot 2.5.2 as it's released, swap using offset and encrypted images, a power cut at one moment of a device's first encrypted
update leaves a board that never starts again without a cable. With a correction of one line, every cut is harmless. The fault is in MCUboot, not in
Tracegale, and was already [reported there](https://github.com/mcu-tools/mcuboot/issues/2991).

## What was tested

MCUboot swaps the new image with the old one, sector by sector, and marks each step in flash. After a power cut it reads the marks and goes on. Our check
before a release cuts the power at random moments of this, and on 30 December 2026 a board didn't start afterwards, for the first time.

The next test left nothing to chance. The emulated board's flash is a file, so a program can read the marks while MCUboot writes them, and cut the
power right after a chosen one. A swap of a 288 KB image has 71 sectors and 142 steps.

## Results

| The cut comes after step 140 of 142 | MCUboot as released | With the correction |
|---|---|---|
| A device's first encrypted update, after an image programmed over a cable | **Never starts again** | Starts, and can go back |
| A later update, from one encrypted image to another | Starts, but **can't go back** to the old image | Starts, and can go back |

Then a cut after one step after another, on a board that's programmed over a cable and gets its first update. The program that cuts is now and then a
moment late, so a few steps were missed, but never step 140.

| | Steps in a swap | Cut after | Result |
|---|---|---|---|
| Swap using offset, encrypted, MCUboot as released | 142 | 141 | **Dead after step 140**, and only there |
| Swap using offset, encrypted, with the correction | 142 | 141 | Always started |
| Swap using offset, not encrypted | 142 | 138 | Always started |
| Swap using move, encrypted | 213 | 213 | Always started |
| Swap using move, not encrypted | 207 | 207 | Always started |

**Random cuts hardly ever find it.** 3,351 more cuts at random moments of an encrypted swap didn't hit that step once, nor did the 534 of
[25 December](2026-12-25-damaged-storage.md).

## The cause

To go on, MCUboot needs the header of the old image, and works out where it is by then. The number of the sector that it compares counts from 1, and the
number of the last sector from 0. So while the last sector is swapped, it looks in the wrong place, and takes the new image's header for the old one's.
That one says "encrypted", there's no key for an old image that never was, and MCUboot gives up, at this start and at every other.

## What we did

- [The guide](../firmware/README.md#encrypted-images) says so, and has the one-line correction as a patch. It's the change that's
  [proposed to MCUboot](https://github.com/mcu-tools/mcuboot/pull/3030), and it fits every version we support that has this kind of swap.
- The check before each release cuts the power after each of the swap's last steps, every time. It fails with MCUboot as released, and passes with the patch.

## What this doesn't show

- It ran on an emulated Cortex-M3 board, not on a real one. The code that decides is the same on all of them.
- How likely it is: the moment is the time it takes to copy one sector, which comes once in an update. With more and smaller sectors it's a smaller part of the swap.
- Swap using scratch wasn't tested.
- For a board that's out with such a bootloader, there's no cure over the air: MCUboot isn't updated by Tracegale.

## How to repeat it

`scripts/ci/firmware-check.sh` runs it for the newest Zephyr, as the last step of `firmware/tests/e2e/run_ota.py`. What each cut did is in
[data/2027-01-01-cut-at-the-last-sector](data/2027-01-01-cut-at-the-last-sector).
