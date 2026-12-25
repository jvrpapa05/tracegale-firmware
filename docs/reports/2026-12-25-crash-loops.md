# A bad build crashes every device, and the fix still gets through

**Headline:** ten emulated boards that crashed 10 to 90 seconds after every start all got the update that mends them, over links as slow as NB-IoT. On NB-IoT, with
45 seconds between two crashes, it took 19 minutes. Before, such a board had 30% of its update after 25.

## What was tested

A build with a fault in it is out in the field. Every device that runs it crashes a while after each start, restarts, and crashes again. Someone mends the fault and rolls out
a new build. Each device then has to fetch it in the time between two crashes.

An emulated Arm board with Tracegale's firmware and the real MCUboot bootloader played this, on Zephyr's own network stack, over a simulated link. The test crashed
it a fixed time after every start. Once its first crash had reached the server, the rollout of an update of 285 KB started. The test ended when the board ran that update and had said so.

## Results

| Link | Crashes after | rc.31: updated after | rc.32: updated after |
|---|---|---|---|
| Wi-Fi | 10 s | 29 s | 31 s, 3 starts |
| LTE-M | 15 s | 2.0 min | 1.9 min, 8 starts |
| LTE-M | 30 s | 1.8 min | 1.8 min, 4 starts |
| LTE-M over MQTT | 15 s | 2.6 min | 2.3 min, 9 starts |
| LTE-M over MQTT | 30 s | 2.2 min | 2.2 min, 5 starts |
| LTE-M, through a cellular modem | 45 s | 9.7 min | 9.1 min, 12 starts |
| 2G | 30 s | 6.9 min | **5.8 min**, 12 starts |
| 2G | 60 s | 5.7 min | **5.0 min**, 5 starts |
| NB-IoT | 45 s | Not within 25 minutes: it had 30% | **18.8 min**, 25 starts |
| NB-IoT | 90 s | 20.4 min | **15.0 min**, 10 starts |

Where the link is fast, there was time enough before, too. On a slow one, a check-in had three things to send before the update, and took up to 36 of the 45 seconds with them.

## What took the time, and what changed

| A device in such a loop | Before | Now |
|---|---|---|
| **Order of a check-in** | Crash report, metrics, logs, and then the update | The update comes right after the crash report, and before it in every second run, so the server still hears of the crash |
| **Where the download goes on** | At the start of the last page of flash that had data | At the exact byte, which RAM remembers over a crash. Pages can be 128 KB, and then a slow link would never have got past one |
| **After a failed attempt** | Waits 5, 10, 20 seconds and so on | 5 seconds each time |
| **When the network comes up** | Waits up to 30 seconds at random | Checks in at once |
| **On NB-IoT** | Zephyr gives up a connection after 3 seconds, which failed at each start | The guide says what to set, and the log names it |

An application can do more: `tracegale_crashes_in_a_row()` tells it how often it has crashed, so that it can start only what the network needs, and leave out what crashes.
[How to](../firmware/README.md#a-way-out-of-a-crash-loop).

## The setup

- **Boards:** QEMU's `mps2/an385` (Cortex-M3), Zephyr v4.5.0, MCUboot in its default mode, flash pages of 4 KB. The bad build and the good one are the same firmware; the test tells the
  first to crash.
- **Links:** those of [Fifteen bad networks](2026-12-25-bad-networks.md): delay, loss and speed as they're typical for each kind of network, both ways.
- **For NB-IoT,** each version of the firmware had the settings that its own guide recommends.
- **Machine:** the test machine in [README.md](README.md), with other work on it.

## What it doesn't show

- **Real radio.** A real modem can take a minute to find its network after each restart. A device that crashes sooner than that can't be reached, and only its application can
  help it then.
- **A crash before the network is up.** The same holds.
- **Every fault.** A build that crashes in the download itself can't fetch another. Its crash report still arrives.

## How to repeat it

`server/test/crash_loop.py` runs the boards. Some of them run before every release. The raw results are in
[`data/2026-12-25-crash-loops/`](data/2026-12-25-crash-loops/).
