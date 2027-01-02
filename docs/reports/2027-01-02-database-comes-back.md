# Devices are answered as soon as the database is back

**Headline:** Up to Tracegale 1.0.2, devices could go on being refused after an outage of the database was over, while the web app already worked again. In one of five runs with a full disk, all
1,200 devices were. The cause was a connection that hangs, which the server waited for. 1.1.0 gives up on one after two seconds. No acknowledged message was lost, before or after.

## What was tested

The full check before 1.1.0 fills the database's disk and then makes room again. This time 558 of 1,200 devices were told that the server is busy once it was back. Repeated, it happened with the released
1.0.2 as well.

**What went wrong:**

1. On a full disk the database stops. Docker starts it again and again, and each time it stops after a fraction of a second.
2. A connection that the server opens in just that moment can hang: the container is gone before it answers. Linux asks again after 1, 2, 3, 4, 5, 7, 11, 19 and 35 seconds.
3. Devices share eight connections. When all eight hang, every device waits until it's told to come back later, also once the database is there.
4. The server would have waited up to two minutes for such a connection. People have connections of their own, so the web app looked fine.

1.1.0 waits two seconds for a connection, and then opens another. The database is on the same machine, so it answers at once or not at all. A device is left waiting for up to five seconds, so whoever is in
line still gets a turn.

**Two tests hold this from now on:**

- **A unit test:** a connection that nobody answers must be given up in time.
- **The crash loop:** the database is ended eight times in a row, each time as soon as it's up, while 600 devices ask. Then 600 others come, and all must be answered. The test also looks at the server's
  connections five times a second: none may ask more than twice again.

## Results

| | 1.0.2 | 1.1.0 |
|---|---|---|
| The crash loop, two rounds each time | Caught in 2 of 2 runs: connections asked again 5 and 8 times | 2 of 2 passed |
| The full disk | 1 of 5 runs: all 1,200 devices refused once it was back | 6 of 6 runs passed: every device answered |
| Acknowledged messages that were lost, in any run | None | None |

Before the correction, 1.1.0 had failed 1 of 6 runs with the full disk.

How often a hanging connection had asked again, counted about twice a second through five crash loops:

| Asked again | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|---|
| 1.0.2 | 72 | 42 | 26 | 25 | 27 | 54 | 100 | 140 | 121 |
| 1.1.0 | 74 | 56 | 0 | 0 | 0 | 0 | 0 | 0 | 0 |

## The setup

- **Machine:** [the test machine](README.md), which the server and the simulated devices share.
- **Server:** the standard stack from Docker Compose: the released 1.0.2, and the code of 1.1.0. For the full disk, the database's folder is a disk of 400 MB in memory.
- **Devices:** 1,200 from `server/cmd/tgload`, half over HTTPS and half over MQTT, each with its own key and certificate.

## What it doesn't show

- **How long devices were refused in the worst case.** Two minutes is the old limit, read from the code. The longest that was seen is about eight seconds, which is when the test ended.
- **Real devices.** Tracegale's firmware comes back after a refusal and keeps what it has. The simulated ones ask once and report the answer.
- **A rate.** Whether all eight connections hang at once is a matter of luck, and the runs are few.

## How to repeat it

`server/test/bad_days.py loop` and `server/test/bad_days.py disk`, as root. The results of every run are in [`data/2027-01-02-database-comes-back/`](data/2027-01-02-database-comes-back/).
