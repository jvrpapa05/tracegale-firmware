# A whole fleet at once, over MQTT too

**Headline:** 100,000 devices on MQTT checked in within two minutes on one six-core machine, with no message lost and none turned away. Before, of only
2,000 devices that came back within ten seconds, 797 got an answer. That fault and three others, which only a crowd can show, are fixed.

## What was tested

Earlier load tests had devices check in over HTTPS. This one adds all that was missing:

- **Check-ins over MQTT,** from 2,000 to 100,000 devices.
- **Updates:** 2,000 devices download an image of 300 KB at the same time, and report it installed.
- **Crashes:** a wave of the same crash, as after a bad update, with a different one behind it.
- **Enrollment:** up to 1,000 new devices with one enrollment key, on a link with a round trip of a second, as on NB-IoT.
- **Everything at the same time,** while people use the web view and the API.

A tool acts as the devices. Each has its own key, certificate and encrypted connection, sends what firmware sends, and waits as firmware does
before it tries again.

## What it found

| A crowd showed | Why | Now |
|---|---|---|
| **MQTT lost most messages** when 2,000 devices came back at once | The broker keeps few messages for each client, and the server was one client. It drops the rest without telling anyone | The server takes the messages over 32 connections, with room for more messages than the broker takes devices |
| **Enrolling over MQTT kept others from it** on a slow link | Devices with one enrollment key share an identity, and the broker keeps only the newest connection of each. Every device was open to that for three round trips | The device sends its request together with the connection, so the server has it at once |
| **A new kind of crash waited** behind thousands of the same | First come, first served | The first five from each place in a build go before all others |
| **The database read every device** for each one that enrolled | A daily limit, new in rc.30, counted without an index | It has one |

Three smaller things came out as well. After a restart of the broker, the server took up to 13 seconds to come back to it, and now takes one. When
a server says that it's busy and when to come back, devices now wait that long. And backups refused the newest kind of key.

## Results

### Before and after

| | rc.30 | rc.31 |
|---|---|---|
| 2,000 devices check in over MQTT within 10 seconds | 797 | **2,000** |
| 20,000 within 30 seconds | 2,304 | **20,000** |
| 100 devices enroll over MQTT within 30 seconds, round trip 1 second | 13 after 5 minutes | **100 after 32 seconds** |
| One check-in over MQTT, round trip 200 ms | 1.11 s | **0.71 s** |
| Messages reach the server after a restart of the broker | 4.8 to 13.4 s | **1.0 s** |
| One more device enrolls, with 100,000 in the project: the query | 22 ms | **0.2 ms** |

The figure for enrollment in rc.30 comes from the tool connecting the way rc.30's firmware did, to rc.31's server.

### 100,000 devices

| Every device checks in once, starting over | Checked in | Second tries | Time to the first reply: median, 95%, 99%, slowest |
|---|---|---|---|
| MQTT, 20,000 devices in 30 seconds | 20,000 | 0 | 43, 56, 83, 153 ms |
| **MQTT, 100,000 in 2 minutes** | **100,000** | **0** | **46, 95, 283, 570 ms** |
| MQTT, 100,000 in 30 seconds, as after an outage | 100,000, the last after 2 minutes 4 seconds | 1,889 | 12, 18, 29, 40 s |

At its peak in the second run, the broker used 99% of one processor thread and 140 MB, the server 72% and 145 MB, and the database 74% and 192 MB.

**HTTPS once more,** 100,000 devices in 30 seconds: 99,395 and 100,000 in two runs at the first try, half of them within 0.2 seconds, with 1% over
0.7 seconds. This run needs 9 of the machine's 12 threads. When other systems used over 3, it was full, and only 61,598 got in at the first try. The
processor time for a check-in is what it was in [November](2026-11-15-load-100k.md).

### Updates, crashes and enrollment

| | HTTPS | MQTT |
|---|---|---|
| 2,000 devices download 300 KB each, all at once, and report it installed | 41 s, 14.8 MB/s | 73 s, 8.3 MB/s |
| 1,000 devices enroll within 30 seconds, round trip 1 second | 62 s | 102 s |
| 1,000 devices each send a crash within 20 seconds | All stored, 0.1 s each | All stored, 0.1 s each |

The server reads about 6 crashes a second, so 3,000 took 9 minutes. **A different crash that arrived while 1,898 others waited was read in 0.8
seconds.**

### Everything at once

For three minutes, 1,200 devices checked in, crashed and updated over both links, while 16 people opened pages, listed everything, and added and removed
devices, keys, symbol files and rollouts. The server was built to stop at the first data race, which is when two tasks touch the same memory without
care. This machine had four times as much to do as it could, which is when such faults show.

| | |
|---|---|
| Data races, restarts, failed requests | **0** |
| Check-ins | 21,000, each stored exactly once |
| Log records | 55,080, each stored exactly once |
| Updates | 1,080, all installed |
| Crashes | 480, all read, and all in the one issue they belong to |
| Requests from people | 7,816, the slowest 5.6 seconds |

A shorter run with enrollment added 1,230 new devices beside all that, each exactly once. This test now runs before every release.

## The setup

- **Machine:** AMD Ryzen 5 8500G (6 cores, 12 threads), a container with 32 GB of memory. The server and the tool that acts as devices share it. So
  do other systems, which used about 2 of the 12 threads during these runs, and a soak test of Tracegale. A machine of its own does better.
- **Server:** the standard stack from Docker Compose, nothing tuned. Tracegale 1.0.0-rc.30, and the code that became rc.31.
- **Broker:** Mosquitto 2.0.22 for rc.30, and 2.0.23 for rc.31.
- **Devices:** `server/cmd/tgload`, with TLS 1.2 and the cipher and curve that firmware uses, and up to 20,000 connections at a time. The round trip of
  a second is a wait before each answer. The 200 ms were measured with the real firmware in the simulator, through a relay that delays every byte.

## What it doesn't show

- **Real radio.** These links are simulated. [Fifteen bad networks](2026-12-25-bad-networks.md) covers loss and cuts, also simulated.
- **MQTT beyond one broker.** Mosquitto uses one processor thread, which is the limit: about 1,000 check-ins a second here. HTTPS uses them all. For more
  than about 50,000 devices, HTTPS comes back from an outage faster.
- **Zephyr's own MQTT library.** It waits for the broker's answers, so with it a check-in takes as long as before, and a crowd that enrolls on slow
  links still gets in its own way.

## How to repeat it

`server/test/load_stack.py` starts a stack for load tests and says where it answers. `server/cmd/tgload` acts as the devices; its first lines say how.
`server/test/everything_at_once.py` runs everything at once. The raw results are in
[`data/2026-12-25-whole-fleets/`](data/2026-12-25-whole-fleets/).
