# Fifteen bad networks, and a modem that hangs

**Headline:** over every network simulated, from weak Wi-Fi to NB-IoT, a device enrolled, sent its crash and updated itself. Of 1,355 log
records, none was lost and none arrived twice. The same runs in every release's check now.

## What was tested

Fifteen emulated boards at once, each with the whole firmware, the real MCUboot and Zephyr's own TCP, against one real server. Between a
board and the server is a cable of its own, which loses, delays, repeats, reorders and damages what passes, as such a link would. Two
boards have a simulated cellular modem on a serial port instead, which Zephyr's own driver dials with.

Each board, on its own: enrolls with a token and checks in; crashes, restarts and sends the crash; downloads an update, with the trouble
in the table; installs it, and reports it.

## Results

| Network | What it does, each way | Checked in after | Crash arrived after | Update downloaded in | Sent and received |
|---|---|---|---|---|---|
| Good Wi-Fi | 3 ms each way, 1 frame in 1,000 lost | 4 s | 2 s | 6 s | 533 KB |
| Weak Wi-Fi | 10 ms, 3% lost | 4 s | 2 s | 36 s | 571 KB |
| Reordered, repeated, damaged | 30 ms; 5% late, 5% twice, 1% damaged | 4 s | 2 s | 41 s | 587 KB |
| One frame in ten lost | 30 ms, 10% lost | 4 s | 2 s | 2.2 min | 669 KB |
| LTE-M | 60 ms, 1% lost, 300 kbit/s | 4 s | 2 s | 53 s | 559 KB |
| LTE-M over MQTT | The same, over MQTT | 8 s | 2 s | 53 s | 612 KB |
| Another address | LTE-M, and a new address and router three times during the update | 4 s | 4 s | 103 s | 585 KB |
| Goes dead | LTE-M, and dead for 20, 75, 5 and 40 s during the update | 4 s | 2 s | 4.9 min | 631 KB |
| Goes dead, over MQTT | The same, over MQTT | 4 s | 2 s | 4.5 min | 655 KB |
| 2G | 250 ms, 3% lost, 60 kbit/s | 8 s | 4 s | 3.1 min | 811 KB |
| 2G, patient TCP | The same, with the setting for slow links | 12 s | 4 s | 3.8 min | 586 KB |
| NB-IoT | 800 ms, 2% lost, 30 kbit/s | 24 s | 17 s | 8.7 min | 1232 KB |
| NB-IoT, patient TCP | The same, with the setting for slow links | 22 s | 17 s | 10.2 min | 581 KB |
| A cellular modem | LTE-M behind a simulated modem, through Zephyr's own driver | 20 s | 32 s | 3.6 min | 680 KB |
| A modem in trouble | The same. During the update it loses its signal, drops the call, and hangs | 18 s | 30 s | 12.2 min | 760 KB |

"Sent and received" is everything on the wire, the image of 284 KB included, or 317 KB with a modem's driver. All fifteen ran at once on one machine.

## What it found

- **A device on a modem could get stuck for good.** Without Ethernet or Wi-Fi, Zephyr has too few buffers for its TCP to send a message of
  1 KB. Once the logs filled one, it never left the device, and neither did the update after it. Fixed in rc.29.
- **A report that never got through kept a device from its update.** The update now goes on by itself, on a new connection. Fixed in rc.29.
- **Zephyr's TCP sends everything again after 0.3 s,** also where an answer takes 2 s. One setting,
  `CONFIG_NET_TCP_INIT_RETRANSMISSION_TIMEOUT=3000`, more than halves what a device on NB-IoT sends. The guide has it, under
  [Cellular](../firmware/README.md#cellular).
- **After three failed calls, Zephyr's modem driver stops trying** (v4.5). The application has to restart the modem, and the guide says how.

## What it doesn't show

- There's no radio. The delays, losses and rates are typical figures for such links, not measurements of one.
- The modem is a program that follows the standards. Real modems have faults of their own.
- Times on real hardware are longer, for example for flash to be erased.

## Setup

Tracegale 1.0.0-rc.29. QEMU's `mps2-an385` board (Arm Cortex-M3) with Zephyr v4.5.0; the server from the same source; [the usual
machine](README.md#the-test-machine). The raw figures are in [`data/2026-12-25-bad-networks.json`](data/2026-12-25-bad-networks.json).

## How to repeat it

In a Zephyr v4.5 workspace with Tracegale's source in its `tracegale` folder:

```sh
python3 tracegale/server/test/bad_networks.py . --out results
```

It takes about 20 minutes. `--only LTE-M` runs only the networks with that in their name.
