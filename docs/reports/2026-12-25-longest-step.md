# Tracegale holds up an application's loop for 8 ms at the most, on a 64 MHz chip

**Headline:** on four kinds of processor core, no call of Tracegale from an application's own loop took longer than 8.3 ms at 62.5 million
instructions a second, not counting the time a chip needs to erase its flash. A whole check-in, with metrics and logs, takes 9 to
16 ms of the loop's time. Connecting would take 1.4 seconds, which is why a thread of its own does that.

## What was tested

Since rc.27, `tracegale_run_engine()` does its work in short steps, and the application has its turn between them.
[The first report](2026-12-24-engine-in-steps.md) measured the steps in Zephyr's simulator, where only the flash takes time. It left the
arithmetic open: encrypting a message, hashing a piece of an image, checking a reply.

This time the emulator counted instructions. Its clock moved 16 ns for each, so a step takes the same time on every run, however busy the
machine is that emulates it. The loop of a small application timed every call, through:

- connecting, and check-ins with metrics and logs, over HTTPS;
- a crash, and its report;
- an update of 282 KB, with the real MCUboot.

## The setup

- The test machine in [README.md](README.md), Zephyr v4.5.0, Tracegale 1.0.0-rc.28.
- QEMU's boards with a Cortex-M3, a Cortex-M4 and a Cortex-M33 (`mps2/an385`, `an386`, `an521`), and with a 32-bit RISC-V core.
- Zephyr's own TCP stack, and TLS 1.2 with a client certificate, in software.

## Results

| Core | Longest call, in check-ins | Longest call, with a crash report | The loop's time for one check-in |
|---|---|---|---|
| Cortex-M3 | 3.1 ms | 3.1 ms | 14 ms |
| Cortex-M4 | 2.6 ms | 3.1 ms | 11 ms |
| Cortex-M33 | 2.4 ms | 3.5 ms | 9 ms |
| RISC-V, 32 bits | 4.8 ms | 8.3 ms | 16 ms |

| An update of 282 KB, on the Cortex-M3 | |
|---|---|
| Longest call | 7.1 ms |
| The loop's time for all of it | 2.7 s, in about 850 calls |

| Connecting, on the Cortex-M4 | |
|---|---|
| With its own thread, as it comes | Nothing the loop notices |
| Inside a call, with `CONFIG_TRACEGALE_CONNECT_BLOCKING=y` | 1.4 s, nearly all of it the TLS handshake's cryptography |

To these, add your flash: a page that's erased takes as long as your chip needs for it, often 85 ms, and that's a step of its own.

## Raw data

[data/2026-12-25-longest-step/](data/2026-12-25-longest-step/): every reading (`check-ins.txt`, `update.txt`), and the application that took
them (`main.c`, `bench.conf`).

## What it doesn't show

- **A real chip.** One instruction every 16 ns is a 64 MHz chip at its best. A real one needs several cycles for some instructions, and may
  wait for its flash. Count on up to twice as long, and read `longest step` in `tracegale status` on yours.
- **Cryptography in hardware,** which many chips have, and which makes the handshake much shorter.
- **A Cortex-M7 or an Xtensa core.** QEMU's board with the first has no working network under Zephyr, and the second wasn't tried.

## How to repeat it

Copy `samples/connect`, put `main.c` and `bench.conf` from the raw data in it, and build it, here for the Cortex-M4:

```sh
west build -b mps2/an386 --no-sysbuild <the copy> -- -DEXTRA_CONF_FILE=bench.conf
qemu-system-arm -cpu cortex-m4 -machine mps2-an386 -nic user,model=lan9118 -nographic \
  -icount shift=4,align=off,sleep=on -kernel build/zephyr/zephyr.elf
```

Provision it for a server, which it reaches at 10.0.2.2, and type `steps`.
