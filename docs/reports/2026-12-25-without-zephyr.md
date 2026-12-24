# The firmware's own tests pass without Zephyr, on a chip with no operating system

**Headline:** Tracegale's firmware, written for Zephyr, now also builds for any other system from the same source files. 137 of its own
tests pass on Linux and on an emulated Cortex-M4 with no operating system at all. An example device without Zephyr enrolled with a
real Tracegale server and checked in, over HTTPS and over MQTT.

## What was tested

Tracegale is made for Zephyr, and stays so. People on other systems asked for it too: one team wrote the device side
[from the protocol document alone](2026-12-16-arduino-port-feedback.md), for want of code they could reuse.

There's still only one source. A header gives the few names of Zephyr's that the shared files use a meaning elsewhere, and a port
fills in the rest: a clock, storage, a TLS connection. That raises three questions:

1. **Does the same code behave the same?** The firmware's test files, unchanged but for what only Zephyr has, ran against a simulated
   port: a clock, storage and flash in memory. They cover check-ins, the engine and its steps, metrics, logs, crash uploads, and
   updates, with the power cut after every step of one.
2. **Does it work for real?** An example device, a Linux program with Mbed TLS, went against a real Tracegale server and its MQTT broker.
   It also met three servers that weren't its own.
3. **Does a port's author find their mistakes?** Two checks run on the author's own device: one tries every function of the port, the other
   the connection. Each was given a list of mistakes to find.

## The setup

- The test machine in [README.md](README.md), Tracegale 1.0.0-rc.28.
- GCC 13 and Clang 18 on Linux, with the address and undefined-behaviour sanitizers, which stop at any wrong memory access.
- GCC 14 for a Cortex-M4, in QEMU's `mps2-an386`, with a C library and no operating system.
- Mbed TLS 3.6.7 and 4.1.1 for the example.

## Results

| Question | Result |
|---|---|
| The firmware's tests on Linux, with GCC and with Clang | 137 of 137, in 2 seconds |
| The same on a Cortex-M4 with no operating system | 137 of 137, in 3 seconds |
| The same on a device that has been up for 49.7 days, when a clock of 32 bits in milliseconds starts over, 13 times at different moments | 1,781 of 1,781 |
| The example against a real server | Enrolled with a key of its own, checked in, and its metrics and logs arrived, over HTTPS and over MQTT |
| A server with a certificate for another name, from another CA, or that a device has | All three refused before anything was sent, with both versions of Mbed TLS |
| Mistakes in a port, found by the port's check | 16 of 16 |
| Mistakes in a connection, found by the connection's check | 13 of 13, among them a modem that never verifies the server |

### What it found

- **Metrics would have been empty on many chips.** On Zephyr, the linker gathers an application's metrics in a section of their own. Many chip
  vendors' linker scripts end the data that start-up code copies to RAM before such a section. Tried that way on the emulated chip,
  a metric was in the list but had lost its name, and nothing warned of it. So without Zephyr, metrics enter themselves in a list.
- **The test of Zephyr's own TLS had tried only one wrong server,** with a certificate from another CA. It now tries all three, and passed.

### What it costs

Tracegale's own code and data on a Cortex-M4, with GCC 14 and `-Os`. The TLS library comes on top.

| | Flash | RAM |
|---|---|---|
| Check-ins, metrics and logs over HTTPS | 14,409 bytes | 6,663 bytes |
| With updates | 23,189 bytes | 7,851 bytes |
| With updates and crash reports | 24,490 bytes | 7,924 bytes |

On Zephyr nothing changed: the header isn't part of those builds.

## Raw data

[data/2026-12-25-without-zephyr/](data/2026-12-25-without-zephyr/): the output of the tests on each compiler and on the Cortex-M4, with the
sizes (`port-check.txt`), of the example against the test server (`example-mbedtls-3.txt`, `example-mbedtls-4.txt`) and against the real server (`server.txt`), and of
the mistakes that were found (`mistakes.txt`). `metric-section/` has the experiment with a linker script of the vendors' form.

## What it doesn't show

- **A real chip without Zephyr.** The Cortex-M4 is emulated, and no port to another RTOS comes with Tracegale yet.
- **Updates and crash reports of a real port.** Their logic is tested against flash and a crash store in memory. The bootloader and the crash
  handler are the port's own.
- **The parts that only Zephyr has:** Tracegale's own thread, the shell, and Zephyr's logging, sockets and coredumps.

## How to repeat it

From Tracegale's folder, on Linux with CMake, Ninja, GCC and Clang. The Cortex-M4 needs a Zephyr SDK and QEMU:

```sh
scripts/ci/port-check.sh
scripts/ci/port-check.sh --example build <Mbed TLS's source>
```
