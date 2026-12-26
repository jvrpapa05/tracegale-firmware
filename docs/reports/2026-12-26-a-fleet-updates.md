# Ten thousand devices update at once, even while they crash

**Headline:** 10,000 devices that all started an update within 5 seconds had it after 2.1 minutes over HTTPS and 5.0 over MQTT, on one machine. When all of them crashed
every 30 seconds, an update that mends them had reached them all after 2.1 minutes over HTTPS and 10.0 over MQTT. Before, after 12 minutes, it had
reached 73 of them over HTTPS, and none over MQTT.

## What was tested

Two days that a fleet has sooner or later:

- **Everyone at once.** The power comes back in a whole region while an update is out, and 10,000 devices start to download 300 KB within 5 seconds.
- **Everyone crashes.** A bad build is on 10,000 devices. Each crashes 30 seconds after every start, and has done so for minutes when an update appears that mends it. Each has to
  fetch it between two crashes.

A tool acts as the devices. Each has its own key, certificate and encrypted connection, keeps what it has of the update over a failure and a crash, and waits as the firmware does
before it tries again.

## Results

| 10,000 devices | Over | rc.32 | rc.33 |
|---|---|---|---|
| Update at the same time | HTTPS | All after 4.3 min | **All after 2.1 min** |
| Update at the same time | MQTT | All after 7.5 min | **All after 5.0 min** |
| Crash every 30 seconds until they have it | HTTPS | 73 of them after 12 min | **All after 2.1 min**, half after 1.1 min |
| Crash every 30 seconds until they have it | MQTT | None after 12 min | **All after 10.0 min**, half after 6.1 min |

The devices that updated at the same time got 24.3 MB a second over HTTPS and 10.0 over MQTT, where it was 11.6 and 6.7. With 5,000 devices that crash,
MQTT takes 4.3 min.

## What it found

| A crowd showed | Why | Now |
|---|---|---|
| **A fleet that crashes hardly got its update** | Every download ran at once, and hardly any came to its end between two crashes | While there's too much to do, 300 of the devices that keep crashing download at a time. The others hear of their update after their next crash. A device that doesn't crash never has to wait |
| **MQTT lost messages while many devices downloaded** | Each asks for four pieces at a time, and the broker had room for one from each. It drops the rest without telling anyone, and the device waits 30 seconds | There's room for eight from each |
| **The database was asked for every piece** whether the device may have it | Each message was looked up on its own | The answer is good for 10 seconds. A device that's revoked is still refused at once |
| **A device that was cut off in four crash reports** couldn't send another for up to a week | Unfinished ones counted until they were a week old | The oldest makes room |
| **The server's log filled up** with a line for every request it refused | No limit | The same line comes 20 times in 10 seconds, and then how many more there were |

**What's left is the MQTT broker.** It does all its work on one processor thread, and 10,000 devices that come back every 30 seconds fill it. The **Server** page now shows how busy it
is. HTTPS uses every processor, so it's the better choice for a large fleet.

## The setup

- **Machine:** AMD Ryzen 5 8500G (6 cores, 12 threads), a container with 32 GB of memory. The server and the tool that acts as devices share it, and the tool takes about 4 of the
  threads. So do other systems, which used about 2, and a soak test of Tracegale. A machine of its own does better.
- **Server:** the standard stack from Docker Compose, nothing tuned. Tracegale 1.0.0-rc.32, and the code that became rc.33.
- **Devices:** `server/cmd/tgload`, with pieces of 999 bytes, four at a time, as the firmware asks for them.

## What it doesn't show

- **Slow links.** These have no delay, so each device could take more than its share of the server. [One board in such a loop](2026-12-25-crash-loops.md) was tested over links as slow as
  NB-IoT, with the real firmware.
- **Devices that restart without a crash report,** such as by their watchdog. They don't take turns.

## How to repeat it

`server/test/load_stack.py` starts a stack for load tests. `server/cmd/tgload update` and `tgload loop` act as the devices; its first lines say how. The raw results are in
[`data/2026-12-26-a-fleet-updates/`](data/2026-12-26-a-fleet-updates/).
