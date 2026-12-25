# What a device costs in the field: 3.5 MB a month, and no flash wear

**Headline:** a device that checks in every hour, with metrics and logs, uses 3.5 MB of data a month over HTTPS and 4.1 MB over MQTT. A normal check-in writes nothing to
flash, not one byte. An update of 284 KB uses 489 KB of data in pieces of 1 KB, and 377 KB in pieces of 4 KB.

## What was tested

Two questions that decide whether a product can afford something in the field: what it costs on a mobile plan, and whether it wears out the flash.

An emulated Arm board ran real firmware with the real MCUboot, on Zephyr's own TCP, against a whole server. A simulated cable between them counted every IP packet both
ways, as a mobile operator does. After each step the board's flash was compared, byte by byte, with what it was before. The board enrolled, checked in ten times,
crashed, and updated itself.

## Results

| | HTTPS | MQTT | HTTPS, messages of 4 KB |
|---|---|---|---|
| **A check-in**, with metrics and about 3 log records | 4,888 bytes in 49 packets | 5,654 bytes in 70 packets | 4,865 bytes in 49 packets |
| Enrollment and the first check-in | 9,057 bytes | 10,815 bytes | 9,106 bytes |
| A crash of 830 bytes: the restart, and the check-in that sends it | 8,503 bytes | 9,283 bytes | 8,351 bytes |
| **An update** of 284 KB, with the restart and the check-in after it | 488,853 bytes | 486,073 bytes | **377,048 bytes** |

**What was written to flash,** outside the slot that the update goes to:

| | |
|---|---|
| **Each of 30 normal check-ins** | **0 bytes** |
| Enrollment | 1.1 KB, once |
| A crash that was sent straight after the restart | 0 bytes |
| An update | 0.5 KB |

A check-in's figure is the middle one of ten. Most were within a few percent of it, over MQTT up to 8%, and one of all 30 took a third more, in 61 packets.
720 check-ins, a month of hourly ones, come to 3.5 MB and 4.1 MB.

More than half of a check-in is opening the encrypted connection, where both sides show their certificates. MQTT takes more because each message is acknowledged twice, by the
broker and by the server.

## What changed

The guide said that an update costs the image and about 60 bytes for each piece. It's about 700 bytes for each piece of 1 KB, with the requests, the headers and the
acknowledgements of TCP. The guide has the measured figures now, and says what larger pieces save.

## The setup

- QEMU's `mps2/an385` (Cortex-M3), Zephyr v4.5.0, Mbed TLS with TLS 1.2 and P-256 certificates, Tracegale 1.0.0-rc.31's code.
- The cable delays each way by 60 ms, as LTE-M does, and loses nothing.
- The device reaches the server by its address. Looking up a name adds a query and an answer.

## What it doesn't show

- **A lossy link,** where some of it is sent again. [Fifteen bad networks](2026-12-25-bad-networks.md) has figures for those.
- **What a modem sends by itself** to stay on its network.
- **Power.** That needs real hardware.

## How to repeat it

`server/test/field_costs.py <workspace>`. The raw results are in [`data/2026-12-25-field-costs.json`](data/2026-12-25-field-costs.json).
