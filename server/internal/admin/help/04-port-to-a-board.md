# Port to a new board
<!-- order: 4 -->
<!-- icon: lucide/circuit-board -->
<!-- summary: What a board needs for Tracegale, and how to check each part. -->

Tracegale has no code for particular boards. A board works if Zephyr gives it four things. Check them in order:

- [ ] A network connection with TCP
- [ ] A place to keep settings
- [ ] A random number generator
- [ ] Enough memory

> Not using Zephyr? [Tracegale without Zephyr](https://jvrpapa05.github.io/tracegale-firmware/without-zephyr/) says what to write instead.

> It's tested on emulators, and built on every change for boards from Nordic, STMicroelectronics, NXP and Espressif. Outside teams run it on their own products, over Wi-Fi and cellular links.

## 1. Networking

Start from something that already connects, such as Zephyr's `samples/net/sockets/dumb_http_server`, or your own application. If it reaches the network, Tracegale will too.

```ini
CONFIG_NETWORKING=y
CONFIG_NET_TCP=y
CONFIG_NET_SOCKETS=y
CONFIG_DNS_RESOLVER=y
```

| Link | What your application sets up |
|---|---|
| **Ethernet** | The driver, and an address: `CONFIG_NET_DHCPV4=y`, or a fixed one with `CONFIG_NET_CONFIG_SETTINGS` |
| **Wi-Fi** | The driver, and the connection, with Zephyr's Wi-Fi management calls |
| **Cellular** | Zephyr's modem driver with PPP (`CONFIG_MODEM_CELLULAR`, `CONFIG_NET_L2_PPP`), the modem in the devicetree, and its power |

The link can come up at any time. Tracegale waits for it, and tries again when it drops.

> [!WARNING]
> **"This device has no way to reach the server"** in the build's output means that the application has no TCP networking yet.

## 2. Settings storage

Check that the board's devicetree has a storage partition:

```sh
grep -r storage_partition boards/<vendor>/<board>/
```

Then turn on settings, as [Add Tracegale to your firmware](03-firmware.md) shows. Allow about 1 KB for credentials, and 2,096 bytes for a crash that couldn't be sent. Without storage, your code must provide the credentials at every boot.

## 3. Random numbers

TLS needs a hardware generator, with `CONFIG_ENTROPY_GENERATOR=y`. Most chips have one.

<details>
<summary>The build stops with "this build's TLS would use Zephyr's test random number generator"</summary>

Zephyr has no generator turned on for your chip, and Tracegale won't ship TLS that an attacker could break. Either:

- Enable the chip's generator: often `status = "okay"` on its `rng` or `trng` node in the devicetree, and its driver.
- Build with your chip vendor's SDK, which usually has a driver.
- Provide a driver.

</details>

> [!CAUTION]
> **Never ship `CONFIG_TEST_RANDOM_GENERATOR`.** It's for emulators, and makes the device's TLS predictable.

## 4. Memory

Tracegale adds about **122 KB of flash and 32 KB of RAM** to an application that has networking but no TLS, and 12 to 16 KB of heap while a connection is open. If the application already uses TLS, it's about **32 KB of flash and 12 KB of RAM**.

Measured on nRF52840, with crash reports, metrics and logs:

| Zephyr | Flash | RAM |
|---|---|---|
| v4.5 | 124,712 bytes | 32,825 bytes |
| v4.4 | 121,196 bytes | 33,113 bytes |
| v3.7 LTS | 121,812 bytes | 30,411 bytes |

<details>
<summary>Why is it that size?</summary>

Most of it is the secure connection, not Tracegale's own code. Shares of flash on v4.5, measured before metrics and logs were added:

| Part | Share |
|---|---|
| TLS: encryption, certificates and the handshake | 61% |
| HTTP client | 9% |
| Tracegale's own code | 9% |
| Name lookup (DNS) | 7% |
| Network code | 7% |
| Other Zephyr code | 7% |

</details>

<details>
<summary>How do I make it smaller?</summary>

| Change | Saves | You lose |
|---|---|---|
| `CONFIG_TRACEGALE_CRASH=n` | 5.6 KB of flash, 2.5 KB of RAM | Crash reports |
| `CONFIG_TRACEGALE_SHELL=n` | 3.1 KB of flash | The `tracegale` commands. Good for products |
| `CONFIG_TRACEGALE_CRASH_KEEP=n` | 0.7 KB of flash | An unsent crash, if the power goes off |
| A smaller `CONFIG_TRACEGALE_CRASH_RAM_SIZE` | The same amount of RAM | The older part of a large crash |
| `CONFIG_TRACEGALE_TRANSPORT_MQTT=y` | About 9 KB of flash | Networks that block port 8883 |

</details>

> [!IMPORTANT]
> **Plan on more than 64 KB of RAM.** 64 KB works only after trimming the network buffers, as `firmware/samples/connect/overlay-qemu.conf` does.

If the device crashes in Tracegale's own thread, raise `CONFIG_TRACEGALE_STACK_SIZE`. With `CONFIG_INIT_STACKS=y`, `tracegale status` shows what's left as **stack free**.

## 5. Crash reports on your chip

| Architecture | Captured | Decoded |
|---|---|---|
| Arm Cortex-M | Yes | Yes |
| RISC-V, such as ESP32-C3 | Yes | Yes |
| Xtensa, such as the original ESP32 | Yes, if you turn it on | Not yet |

On Zephyr v3.7, a backtrace shows only the crashing function and its caller on Cortex-M, and only the crashing function on RISC-V. v4.4 and later show it all.

## 6. Try it end to end

1. Build with `CONFIG_TRACEGALE_SHELL_TEST=y`, and flash.
2. [Add the device](02-add-device.md), and [upload the build's ELF file](05-symbol-files.md).
3. On the device, run `tracegale test crash`. It restarts. Give it a minute, or run `tracegale connect`.

> [!TIP]
> **It worked if:** the crash is under **Issues**, with a backtrace that ends in your shell command.

### Check that a crash survives a power cut

1. Take the network away: unplug the cable, or turn off the access point or modem.
2. Run `tracegale test crash`. After the restart, `tracegale status` shows a **crash waiting**.
3. Run `tracegale connect`, and wait until the log says `Saved the crash, so a power loss can't lose it`.
4. Switch the board off for ten seconds, then on. `tracegale status` still shows the crash.
5. Bring the network back. The crash appears under **Issues**.

<details>
<summary>No crash is waiting after step 2?</summary>

Your chip or bootloader clears RAM at reset. Use Zephyr's flash coredump backend instead: see "Crash reports" in the firmware reference.

</details>

Next: [Upload symbol files](05-symbol-files.md).
