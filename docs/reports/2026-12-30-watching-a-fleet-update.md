# Watching ten thousand devices update costs the devices nothing

**Headline:** Since 1.0.1 a download shows its real percentage, to everyone who has its page open. With 10,000 devices updating at once and 20 people watching, the
devices were as fast as with 1.0.0: 2.0 minutes over HTTPS and 5.7 over MQTT. The database wrote as much as before. Over MQTT it used 18% more processor
time, since the open pages were drawn a quarter more often.

## What was tested

1.0.0 knew a download's progress in steps of 10%, as the database gets them. 1.0.1 remembers every piece, and tells the pages that show it. That mustn't slow down an
update of a whole fleet, so both versions had to do the same:

- 10,000 devices start to download the same 300 KB update within 5 seconds, once over HTTPS and once over MQTT.
- Meanwhile 20 people have the rollout's page open. Each page waits for news and is then drawn again, at most about once a second.

## Results

Three runs of each version, in turns. The figures are averages, except where it says otherwise.

| 10,000 devices, 20 people | HTTPS, 1.0.0 | HTTPS, 1.0.1 | MQTT, 1.0.0 | MQTT, 1.0.1 |
|---|---|---|---|---|
| All updated after | 123 s | 119 s | 337 s | 344 s |
| Fastest and slowest run | 111 to 136 s | 115 to 125 s | 324 to 346 s | 332 to 354 s |
| Rows of updates changed in the database | 127,000 | 128,000 | 118,000 | 119,000 |
| Processor time of the database (two runs each) | 189 s | 192 s | 364 s | 429 s |
| Processor time of the server (two runs each) | 178 s | 182 s | 591 s | 614 s |
| Times that the 20 pages were drawn | 605 | 633 | 4,766 | 5,952 |
| Pages that failed | 4.2% | 6.4% | None | None |

All 10,000 devices had the update in every run.

## What it found

**People wait behind the devices.** With either version, some pages said "The database isn't answering" while 10,000 devices downloaded over HTTPS at once: between 1% and 14% of
them in a run. They came back by themselves, and the devices weren't affected. Pages and devices share the server's connections to the database, and most of
its work in those two minutes is noting how far each device has come. [1.0.2 mends it](2026-12-30-people-first.md).

## The setup

- **Machine:** [the test machine](README.md), which the server, the simulated devices and the simulated people share.
- **Server:** the standard stack from Docker Compose, nothing tuned: 1.0.0, and the code that became 1.0.1.
- **Devices:** `server/cmd/tgload`, each with its own key, certificate and encrypted connection.
- **People:** a script that does what the page's own script does: it waits on `/live`, fetches the page, and waits a second.

## What it doesn't show

- **Real browsers.** They wait longer when a page takes long to draw, so they ask for less than this script did.
- **Small differences.** Runs of the same version differ by up to 20% over HTTPS, so a few percent between the versions mean nothing.

## How to repeat it

`server/test/load_stack.py` starts a stack for load tests, and `server/cmd/tgload update` acts as the devices. Keep the rollout's page open in some browsers meanwhile.
Every run's figures are in [`data/2026-12-30-watching-a-fleet-update/`](data/2026-12-30-watching-a-fleet-update/).
