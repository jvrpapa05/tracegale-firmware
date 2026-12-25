# Years of updates don't slow the pages down

**Headline:** for 100,000 devices with a year of updates behind them, the overview takes the database half a second, and no longer grows with the past. Before, it
took 3 seconds and a bit more with every update, and a page gives up after 5. An issue that struck 100,000 times opens in under a tenth of a second.

## What was tested

[An earlier test](2026-12-24-pages-at-100000-devices.md) timed every page for 100,000 devices. But its fleet was young: it had had one update, and no issue had struck more
than 100 times. This one has a past:

- **51 rollouts,** one every three weeks for a year to each of three kinds of board. That's 1.7 million updates of single devices.
- **1,000 issues,** and one of them struck 30,000 devices 100,000 times, as after a bad update.
- As before: 35.8 million check-ins and a million log records.

Each question that a page asks the database was asked five times, and the middle one counts.

## Results

| What's asked | Tracegale 1.0.0-rc.31 | rc.32 | What changed |
|---|---|---|---|
| Overview: the rollouts under way | 1,499 ms | **54 ms** | It counted the devices of every rollout there had been, one by one. Now only of those it shows, and from an index |
| Overview: what happened last | 609 ms | **24 ms** | It sorted all 1.7 million updates to find the last eight |
| Overview: crashes by version, 14 days | 467 ms | **100 ms** | It looked up the version for each of 60,000 crashes. There were six builds |
| Issues: the list | 194 ms | **9 ms** | A page of 25, where it was the newest 200 |
| A device's page: the names of its issues | 194 ms | **1 ms** | It counted the devices of 200 issues to name a few |
| The issue that struck 100,000 times | 156 ms | **8 ms** | An index |
| Its builds | 231 ms | **22 ms** | An index |
| The last page of its 5,000 | Wasn't there | **67 ms** | Lists stopped at the newest 200 |

**The overview in all:** about 2.9 seconds before, and 0.5 now. Nothing that any page asks takes more than 0.28 seconds.

Two smaller things came out as well. PostgreSQL compiles queries that it expects to be long, and spent more time on that than some of them took to run, so it no longer does for
Tracegale. And one question that looked faster in a first try was slower in every fair comparison, so it stayed as it was.

## What it doesn't show

- **One person at a time,** on a six-core machine. On two cores, expect two to four times these figures. That's also why the old overview's 3 seconds mattered: there it would have
  shown an error.
- **What the disk does.** The figures are for data that's in memory, as with a page that someone keeps open.

## The setup

The test machine in [README.md](README.md), with PostgreSQL 16 in a container with its default settings. Other systems used about a third of the machine at the same time.

## How to repeat it

Give the test an empty PostgreSQL database. It fills it with 7 GB, which took 32 minutes on this busy machine. Later runs take seconds.

```sh
cd server
TRACEGALE_SCALE_DSN=postgres://… go test ./internal/store -run TestPagesAtScale -v -timeout 90m
```

The raw figures are in [`data/2026-12-25-long-histories/`](data/2026-12-25-long-histories/).
