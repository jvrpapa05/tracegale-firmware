# How far one server goes

What one Tracegale server handled on one machine, how it was measured, and what to add when a fleet outgrows it.

## In short

One machine with 6 cores, running the standard stack from Docker Compose, with nothing tuned:

| | HTTPS | MQTT |
|---|---|---|
| **100,000 devices that check in every hour** | 28 a second, about 1% of what it can do | The same, about 3% |
| **All 100,000 come back within 30 seconds**, as after an outage | All are in at once | All are in after 2 minutes, with second tries |
| **Most check-ins a second** | About 3,300 | About 1,000 |
| **10,000 devices update at the same time,** 300 KB each | 2.1 minutes, 24.3 MB a second | 5.0 minutes, 10.0 MB a second |
| **10,000 devices crash every 30 seconds, and an update appears that mends them** | All have it after 2.1 minutes | After 10.0 minutes |
| **Crashes** | Stored as they come. About 6 a second are read, new kinds first | The same |

A million devices that check in every hour used on average 68% of one processor thread, and 450 MB of memory for the whole server.

> [!TIP]
> **More than about 50,000 devices? Choose HTTPS.** The MQTT broker uses one processor thread, and nginx uses them all, so a large fleet comes back
> from an outage faster over HTTPS. Day to day, both have plenty of room.

## How it was measured

- **The devices:** `server/cmd/tgload`, a development tool, acts as devices. Each has its own key and certificate, made through the admin API as a
  person would, and its own TLS connection. It sends what firmware sends, and waits as firmware does before it tries again. It checks in, sends
  crashes, downloads updates and enrolls, over HTTPS and MQTT.
- **The worst case it models:** every device coming back at once after an outage, within the 30 seconds over which the firmware spreads itself
  (`CONFIG_TRACEGALE_NET_WAKE_JITTER_S`).
- **The server:** the standard Docker Compose stack, unchanged, from a fresh install. The load reaches nginx and the broker at their containers' own
  addresses, as traffic from outside does; Docker's port proxy on the loopback address would be a bottleneck that production doesn't have.
- **The machine:** one host with 12 processor threads, running both the server and the load, so the figures are a floor: the tool's own TLS work
  competes with the server's.

## Results

The full reports, with raw data: [100,000 devices over HTTPS](../reports/2026-11-15-load-100k.md),
[1,000,000 devices](../reports/2026-11-15-load-1m.md),
[a whole fleet over MQTT, with crashes, updates and enrollment](../reports/2026-12-25-whole-fleets.md), and
[a whole fleet that updates at once, even while it crashes](../reports/2026-12-26-a-fleet-updates.md).

### Check-ins over HTTPS

Measured on 2026-11-15 with 100,000 devices, made through the admin API in 75 seconds.

| Every device checks in once, starting over | Checked in | Told `server_busy` | Time to `HELLO`'s reply: median, p95, p99, slowest | Check-ins a second |
|---|---|---|---|---|
| 120 seconds | 100,000 | 0 | 30, 52, 55, 68 ms | 833 |
| **30 seconds, the firmware's own window: a fleet back from an outage** | **100,000** | **0** | **61, 136, 198, 454 ms** | **3,322** |
| 15 seconds, past this machine's limit | 83,752 | 16,244 | 3.0, 10.8, 12.3, 20 s | 2,353 |
| 10 seconds | 89,670 | 9,846 | 3.1, 11.8, 15.6, 24 s | 2,406 |

Each check-in is two messages, `HELLO` and `METRICS`, each written to the database before its reply.

- **Past the limit, it degrades and recovers.** Squeezed into 15 or 10 seconds, about one device in ten was told `server_busy`, which firmware
  answers by coming back when the server says, 30 seconds later. Nothing failed, and the next run, two minutes later, was clean.
- **Memory isn't the limit:** with 100,000 devices the whole stack used about 400 MB.
- **Storage:** 100,000 devices after four rounds of check-ins took 295 MB in the database.

### Check-ins over MQTT

Measured on 2026-12-25, on the same machine, which other systems also used by then.

| Every device checks in once, starting over | Checked in | Second tries | Time to `HELLO`'s reply: median, p95, p99, slowest |
|---|---|---|---|
| 20,000 devices, 30 seconds | 20,000 | 0 | 43, 56, 83, 153 ms |
| **100,000 devices, 120 seconds** | **100,000** | **0** | **46, 95, 283, 570 ms** |
| 100,000 devices, 30 seconds, past the broker's limit | 100,000, the last after 124 seconds | 1,889 | 12, 18, 29, 40 s |

- **The broker is the limit:** Mosquitto does all its work, TLS included, on one processor thread, about 1 ms for each check-in.
- **No message is lost.** The broker has room for more messages than it takes connections (20,000).
- **How busy it is:** the **Server** page and `tracegale_mqtt_broker_busy_ratio` say it.

### Updates

Measured on 2026-12-26 with 10,000 devices and an image of 300 KB, which each device asks for in 300 pieces, four at a time.

- **With more requests than it can take,** the server has a device come back in half a minute, and the download goes on where it was.
- **Devices that keep crashing take turns** while there's too much to do: 300 at a time, so that each gets to the end between two crashes. The others hear of their update after their
  next crash. Without that, every download crawls, and hardly any ends. A device that doesn't crash hears of its update at once.

## When a fleet outgrows one server

What helps today, in this order, measuring between steps with the server's own measurements (see "Monitor" in
`README.md`):

1. **HTTPS for devices on MQTT,** once `tracegale_mqtt_broker_busy_ratio` comes near 1. The broker has one thread, so a bigger machine doesn't help it.
2. **A bigger machine, especially for the database.** It does the most work: every check-in, report and log record ends in
   a write. Watch `tracegale_db_connection_waits_total` and the database's own CPU and disk. A faster disk, more memory and
   more cores help before anything else; nginx already spreads TLS over every core.
3. **Spread check-ins in time.** A longer `CONFIG_TRACEGALE_NET_WAKE_JITTER_S` turns a fleet coming back from an outage into
   a gentler wave, at the cost of a slower first report. Devices told `server_busy` wait and try again, so an overloaded
   server catches up by itself; it never loses what devices still hold.
4. **Keep less.** Shorter retention (`TRACEGALE_LOGS_RETENTION_DAYS` and the others) keeps the database small, and
   whole days of metrics and logs go at once, cheaply.

Not supported yet, and needed to go beyond one machine:

- **The database on its own machine.** The server's connection to PostgreSQL has no TLS, which is safe only on the stack's
  own internal network, and that network has no route out. The server refuses to start with any other database host.
- **Several servers.** Each server listens on one Unix socket that nginx reaches; a second server container would replace
  the first one's socket. Over MQTT, the broker's shared subscription is already ready to split messages between servers.
