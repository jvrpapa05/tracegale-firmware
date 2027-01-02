# People get their pages while ten thousand devices update

**Headline:** While 10,000 devices downloaded an update at once over HTTPS, 6% of the web app's pages failed with Tracegale 1.0.1, and some took 16 seconds. With 1.0.2 none
of 3,148 failed, and the slowest took 1.2 seconds. The devices had their update just as fast, and the database worked a fifth less.

## What was tested

[An earlier test](2026-12-30-watching-a-fleet-update.md) had found that people wait behind the devices. All shared the server's eight connections to the database, and in
those two minutes thousands of devices stood in line for one. 1.0.2 changes two things:

- **People have four connections of their own,** which no device can take.
- **How far the downloads are is written once a second for all devices together,** and no longer in a statement for each device.

Both versions had to do the same:

- 10,000 devices start to download the same 300 KB update within 5 seconds, once over HTTPS and once over MQTT.
- Meanwhile 20 people have the rollout's page open. Each page waits for news and is then drawn again, at most about once a second.

## Results

Two runs of each version, in turns. The figures are averages, except where it says otherwise.

| 10,000 devices, 20 people | HTTPS, 1.0.1 | HTTPS, 1.0.2 | MQTT, 1.0.1 | MQTT, 1.0.2 |
|---|---|---|---|---|
| **Pages that failed,** in both runs | 77 of 1,315 | **0 of 3,148** | 0 of 12,317 | 0 of 12,171 |
| Slowest page | 16.1 s | 1.2 s | 2.2 s | 0.6 s |
| Half of the pages took less than | 116 ms | 284 ms | 88 ms | 90 ms |
| Times that the 20 pages were drawn | 619 | 1,574 | 6,158 | 6,086 |
| All updated after | 118 s | 115 s | 352 s | 343 s |
| Processor time of the database | 199 s | 157 s | 450 s | 432 s |
| Processor time of the server | 180 s | 198 s | 623 s | 608 s |
| Transactions in the database | 228,000 | 129,000 | 535,000 | 385,000 |

All 10,000 devices had the update in every run.

Over HTTPS, a usual page took longer than before: a quarter of a second. With 1.0.1 many pages waited in line until they gave up, and only the lucky ones were drawn. With
1.0.2 people saw two and a half times as many pages, on a machine that was fully busy. Drawing those is also why the server used 10% more processor time.

## The setup

- **Machine:** [the test machine](README.md), which the server, the simulated devices and the simulated people share.
- **Server:** the standard stack from Docker Compose, nothing tuned: 1.0.1, and the code that became 1.0.2.
- **Devices:** `server/cmd/tgload`, each with its own key, certificate and encrypted connection.
- **People:** a script that does what the page's own script does: it waits on `/live`, fetches the page, and waits a second.

## On a machine that's too busy

Added on 2027-01-02. For one night, others on the same host took about half of the test machine's processor. The test of everything at once (1,200 devices and 12 people for three minutes, on a server that Go's race detector slows down) ran there with both
versions in turns, three times each:

| | 1.0.1 | 1.0.2 |
|---|---|---|
| Runs in which something failed | 3 of 3 | 1 of 3 |
| Runs in which a person's page or request failed | 3 | None |
| Runs in which devices were told that the server is busy, and to send again later | 2 | 1 |

Three runs each are few, so this shows a direction and no rate.

## What it doesn't show

- **Real browsers.** They wait longer when a page takes long to draw, so they ask for less than this script did.
- **Small differences.** Runs of the same version differ by a few percent, so the devices' few seconds between the versions mean nothing.
- **More people at once.** With hundreds of open pages, people would wait for each other. The devices wouldn't notice.

## How to repeat it

`server/test/load_stack.py` starts a stack for load tests, and `server/cmd/tgload update` acts as the devices. Keep the rollout's page open in some browsers meanwhile.
Every run's figures are in [`data/2026-12-30-people-first/`](data/2026-12-30-people-first/).
