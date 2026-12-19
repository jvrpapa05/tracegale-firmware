# What machine the server needs, measured

**Headline:** the whole Tracegale server, Docker included, installs, passes all 36 end-to-end checks and serves devices on
a machine with **1 core and 1 GB of memory, and no swap**. That machine checked in 10,000 devices within 30 seconds, and
brought a fleet of 100,000 back after an outage within 4 minutes. With **2 cores and 2 GB**, 100,000 devices checking in
over 2 minutes were all answered, 99% within 62 ms, and the whole fleet was back after an outage within 2 minutes 11
seconds. The test found one problem, now fixed: building every image at once needs more than 1 GB.

## What was tested

The recommended sizes in the server guide were estimates from larger machines. This test runs the server on small machines
and pushes it.

`server/test/size_test.py` makes a small machine out of the test machine: a Docker daemon of its own, in a Linux control
group (a systemd slice) with that machine's limits on CPU and memory, and no swap. Everything a real install runs counts
against the limit: Docker itself, the image builds, and every container of the stack. The tests run outside the limit, so
the load tool's own work doesn't take the small machine's CPU. On each small machine, one after another, as on a real one:

1. **Build** every image, from nothing: base images downloaded and everything compiled, as installing or upgrading does.
2. **The end-to-end test** (`server/test/e2e_compose.py`): the real firmware, built for Zephyr's simulator, connects and
   sends its metrics and logs; rollouts are uploaded, offered and paused; the stack restarts and survives losing its
   database; 36 checks in all, and 48 with an emulated Arm board whose real crashes are decoded.
3. **Load:** a fresh install, then 10,000 and 100,000 devices made through the API, each a real TLS client with its own
   certificate, as in [the 100,000-device test](2026-11-15-load-100k.md). Each count checks in three ways:
   - spread over 2 minutes;
   - all within 30 seconds, as a fleet does when its network comes back after an outage, counting only first tries;
   - all within 30 seconds, with devices turned away or not answered trying again 30 to 60 seconds later, up to five
     times, as firmware does. This shows how long a whole fleet takes to come back.

For each phase it records the peak memory, the out-of-memory kills, and the CPU used. Memory is given two ways: everything,
including the file cache, which the kernel gives back when it needs room; and the programs' own memory, which must fit.

## The setup

- The test machine in [README.md](README.md). The small machines were 1 core and 1 GB, 2 cores and 2 GB, and 4 cores and
  4 GB, each without swap.
- Inside each, `docker:28-dind` (pinned by digest) as the machine's Docker, and nginx set to one worker per core, as
  `auto` does on a real machine of that size.
- Tracegale at commits `4939cc3` to `6eb53a1`, the code of 1.0.0-rc.15 plus the size test itself.

## Results

### Installing and upgrading

| Machine | Build every image at once | One at a time | The largest single image |
|---|---|---|---|
| 1 core, 1 GB | **Failed:** the kernel killed Docker's own daemon for memory | Passed, in 3 minutes | 643 MB of the programs' own memory |
| 2 cores, 2 GB | Passed, in 94 s, with up to 1,028 MB | | |
| 4 cores, 4 GB | Passed, in 64 s, with up to 963 MB | | |

**Found and fixed:** Docker Compose builds every image at once, which needs about 1 GB on its own. `upgrade.sh` and every
install step in the docs now build them one at a time, which on a large machine costs little, because the images share
their common steps.

### Running

| Machine | End-to-end checks | The stack at rest, all memory | Programs' own memory, at most, under load | Database after the tests |
|---|---|---|---|---|
| 1 core, 1 GB | 36 of 36 passed; 48 of 48 with crashes decoded | 393 MB | 331 MB | 181 MB |
| 2 cores, 2 GB | 36 of 36 passed | 485 MB | 321 MB | 199 MB |
| 4 cores, 4 GB | 36 of 36 passed | 492 MB | 866 MB | 210 MB |

Docker alone used 26 to 28 MB. No phase on any machine had an out-of-memory kill once images were built one at a time.
The 4-core machine used more memory under the heaviest load because it held more connections open at once.

### Devices checking in

Every check-in is a new TLS connection with the device's own certificate, a `HELLO` and a `METRICS` report, each written to
the database before its reply.

| Machine | 10,000 within 30 s | 100,000 over 2 minutes | 100,000 within 30 s, first tries | 100,000 within 30 s, with retries: all back after |
|---|---|---|---|---|
| 1 core, 1 GB | **All**, 99% within 157 ms | 70% | 55% | **3 min 48 s** |
| 2 cores, 2 GB | **All** | **All**, 99% within 62 ms | 69% | **2 min 11 s** |
| 4 cores, 4 GB | **All** | **All** | 90% | **1 min 50 s** |

The limit is the CPU, not the memory. At it, a device either can't connect in time or, at 4 cores, is told `server_busy`;
both are tried again 30 to 60 seconds later by firmware, which is why every fleet got back in full. A 1-core machine
answered at most about 520 check-ins a second, 2 cores about 1,000, and 4 cores about 1,650. Day to day, a fleet of
100,000 checking in hourly sends about 28 a second.

The raw results for every machine, with each run's summary, are in
[data/2026-12-20-server-sizes/](data/2026-12-20-server-sizes/2-cores-2-gb/results.json).

## What it doesn't show

- **A control group isn't a separate computer.** The limits are the kernel's own, the same a VPS's are, but the disk was the
  test machine's fast SSD, and a slow cloud disk would slow the database. Memory bandwidth and CPU speed were the test
  machine's: a 2026 desktop processor. Older or shared virtual cores are slower.
- **The load tool shared the machine.** It ran outside the small machine's limits, but on the same host, and held back its
  own starts when it had 20,000 connections open; those devices started later than the 30 seconds asked.
- **No long run.** Each test lasted minutes. Storage over weeks follows from the earlier measurements: metrics from 100,000
  devices checking in hourly take about 55 GB for 30 days.
- **Crashes were decoded on the smallest machine only.** A fourth run at 1 core and 1 GB gave the end-to-end test an
  emulated Arm board too, whose real crashes were decoded into backtraces: all 48 checks passed, with at most 331 MB of
  the programs' own memory. Decoding at scale, many crashes at once, wasn't loaded.
- **x86-64 only.** Arm machines remain untested.

## How to repeat it

As root, on a Linux machine with Docker, systemd and Go, after building the simulator firmware the end-to-end test uses:

```sh
python3 server/test/size_test.py --serial 1 1 <zephyr.exe> results-1c1g 10000 100000
python3 server/test/size_test.py 2 2 <zephyr.exe> results-2c2g 10000 100000
```

`--serial` builds one image at a time; without it, everything is built at once. `--swap GB` allows swap. Each run takes 25
to 40 minutes, and removes its daemon, data and limits at the end.
