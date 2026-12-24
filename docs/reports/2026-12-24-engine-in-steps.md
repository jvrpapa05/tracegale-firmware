# An update survives a power cut after any of its steps, and never holds up the application

**Headline:** an application's own loop can now run all of Tracegale, and no call it makes waits for the network. The longest took
177 ms, on flash that needs 85 ms to erase a page. And after every one of the 119 steps in which an update was downloaded and
installed, the power was cut, updates were paused, or the application took the memory for itself: every time, the device ended up with
the new firmware, and nothing was written that shouldn't have been.

## What was tested

Until 1.0.0-rc.26, one call of `tracegale_run_engine()` made a whole check-in, which with an update could take minutes. In rc.27 each
call takes one short step, and the application has its turn between them. That raises two questions:

1. **How long can one step take?** Every update test ran one step at a time, on simulated flash as slow as a common chip's, with the time
   of each step measured.
2. **What if something happens between two steps?** A new device was offered an image, and one of three things happened after the
   first step of its check-in. Then a new device again, and after the second step, and so on to the last:
   - the power was cut, and the device restarted;
   - the application paused updates, and later allowed them again;
   - the application gave the update up, erased the memory it was going to, and filled it with data of its own.

   The device then had to end up running the new firmware, and to report nothing but that it did. While paused, or given up, not one
   byte of that memory could change.

The code that reads what the server sends can now stop at any byte too, and go on later. So it was fuzzed: each input was read twice,
once whole and once in random pieces with pauses, and both had to give the same replies.

## The setup

- The test machine in [README.md](README.md), Zephyr v4.5.0, Tracegale 1.0.0-rc.27.
- The steps were timed on Zephyr's simulator, whose clock stands still while code runs and moves while its flash is busy: 85 ms to
  erase a 4 KB page, and 82 µs to write 8 bytes.
- The rest of the firmware's tests ran too: against a real TLS server, on an emulated 64 KB Arm board and on RISC-V, through the real
  MCUboot with power cuts and rollbacks, and against the whole server with its broker.
- The firmware's full check then passed on the ten other versions Tracegale supports: Zephyr v3.7 and v4.1 to v4.4, and the nRF Connect
  SDK v2.9 to v3.4.

## Results

| Question | Result |
|---|---|
| Longest step of any update test | 177 ms: one page erased for the image, and one that settings storage erased for itself |
| Longest call from an application's own loop, against a real TLS server | Under 1 ms on the simulator, and 10 ms on the emulated board through updates with the real MCUboot |
| Power cut after each step | 46 steps one request at a time, 73 with several on their way: the new firmware installed every time |
| Paused after each step | The same 119: nothing written while paused, and installed once allowed |
| Given up after each step | The same 119: the application's data untouched, nothing reported to the server, and installed when offered again |
| Fuzzing, five minutes for each link | 12.9 million sessions of the MQTT client and 4.2 million of the HTTPS reader: no crash, and no difference |

### What it found

Trying every step found two faults, which are fixed. Both needed the application to act in the moment between the end of a download and
its installation, and nobody had reported either:

- Paused then, Tracegale still erased the end of that memory, and asked for the image to be installed.
- Given up then, with the application already using the memory, Tracegale took the application's data for the image, and told the
  server it was damaged.

Tests that act at a few chosen moments had passed.

### What it costs

| | rc.26 | rc.27 |
|---|---|---|
| Flash, HTTPS, on a Cortex-M4 | 115,984 bytes | 117,332 bytes |
| RAM, the same build | 32,917 bytes | 33,146 bytes |
| Updates, flash and RAM | 10,240 and 761 bytes | 10,716 and 1,000 bytes |
| Stack left at the deepest, of 4,000 bytes, on a 64 KB Cortex-M3 | 1,624 bytes | 1,816 bytes |

Those figures include Mbed TLS, and are for Zephyr v4.5. On older versions HTTPS grew by up to 1.6 KB of flash, and MQTT by 1.8 to 2 KB
and 290 bytes of RAM. What a step has to remember for the next one moved from the stack to RAM.

An application whose own loop runs Tracegale also has a thread that only connects, with 4 KB of stack on Arm, or none with
`CONFIG_TRACEGALE_CONNECT_BLOCKING`. One that only calls `tracegale_check_in()` doesn't have it: the linker leaves it out.

## Raw data

[data/2026-12-24-engine-in-steps/](data/2026-12-24-engine-in-steps/): the output of the update tests (`ota-steps.txt`), of the fuzzers
(`fuzz.txt`), and what the full check says of stack, sizes and calls, with rc.26's figures (`check.txt`).

## What it doesn't show

- **Real chips.** The simulator's clock doesn't count arithmetic, such as hashing 4 KB or encrypting a message. On a board,
  `longest step` in `tracegale status` is the real figure.
- **Larger pages.** Some chips erase 128 KB at once and need up to 2 seconds for it. A step is then as long as that.
- **A power cut inside a step.** That's what the tests with the real MCUboot are for, which cut it at arbitrary moments, though not at
  every one.
- **Days of running.** A soak test is next.

## How to repeat it

In a Zephyr workspace with Tracegale as a module, from its folder:

```sh
west twister -T firmware/tests/ota -p native_sim -s tracegale.ota.steps
west twister -T firmware/tests -p native_sim          # every unit test
scripts/ci/fuzz-firmware.sh 300                       # needs clang with libFuzzer
```
