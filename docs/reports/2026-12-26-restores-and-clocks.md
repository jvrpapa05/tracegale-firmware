# After a restore, and with a wrong clock

**Headline:** a restored server takes back the devices that its backup never knew, as soon as someone says so, and lets no stopped update run again. After a clock that was hours, a year or
27 years wrong, all 200 devices were answered within 10 seconds, and nothing was lost. Before, a server that started with its clock eight hours ahead shut out every device on MQTT for seven hours once it was right.

## What was tested

A backup is as old as it is. What happened after it is gone with the old server, and the new one has to cope: with devices that it never heard of, and with decisions that it
doesn't know were taken. And a server believes its clock. Machines start hours ahead when their hardware clock runs on local time, or in the year 2000 when its battery is empty,
until the network sets them right.

**The restore.** A server with a device, a symbol file and a rollout was backed up while it ran. Then work went on: a second device was added, and the rollout was ended. The server was
removed with all its data, and the backup restored into a new install. Both devices run the real firmware. A second test did the same with an install from a release, in another folder.

**The clock.** Every part of the server read its time from a clock that the test could set, while 200 devices checked in over HTTPS and MQTT:

- **Ahead after a power cut.** A server that had been running lost its power, and started eight hours ahead. A while later its clock was set right.
- **Ahead during the installation.** The server was installed, and its devices were added, with the clock eight hours ahead.
- **A leap.** The clock was set a year ahead while the server ran, and set right after about a minute. The clean-up of old records, usually once an hour, ran every 15 seconds.
- **A dead battery.** The server lost its power, and started in the year 2000. After half a minute the clock was set right.

## Results

| | 1.0.0-rc.32 | Now |
|---|---|---|
| A device added after the backup | Refused for good | Listed as unknown. Checks in once an administrator takes it back |
| A rollout ended after the backup | Runs again | Waits until someone resumes it |
| An install from a release, on a new host | The updater worked in the old host's folder | In the new one |
| It starts eight hours ahead after a power cut, then the clock is set right | **No device on MQTT is answered for seven hours** | All 200 after 1.3 s |
| The clock is eight hours ahead during the installation, then set right | **No device is answered for seven hours,** over HTTPS or MQTT | All 200 after 1.4 s |
| The clock leaps a year ahead for a minute | **Every record is gone:** check-ins, metrics and logs. Then no device is answered until the next clean-up, up to an hour | Nothing is gone. All 200 after 5.2 s |
| The server starts in the year 2000, then the clock is set right | **No device on MQTT is answered,** until the server writes its list of revoked certificates anew, once a day | All 200 after 9.1 s |

"Answered after" is from setting the clock until all 200 devices were answered, those over MQTT too. Nothing acknowledged was lost in the "Now" runs: 9,247 messages, each looked up in the database.

## What it found

- **Certificates were good from one hour before they were made.** Made with a clock that's eight hours ahead, they aren't good yet for seven hours once it's right. That goes for the server's own and for
  each device added meanwhile. They're good from two days before now.
- **The list of revoked certificates has dates too,** and the MQTT broker refuses *everyone* while it isn't good yet, or no longer. The server notices now that its clock was set, and writes the list anew.
- **The hourly clean-up believed any clock.** One that's far from when the server last ran isn't believed for a day now: nothing is deleted for its age, and the overview says why.
- **Records go into a part of the database for their day,** made ahead for a week. On a day further away there was none, so devices were told to come back later. It's made as soon as the clock is set now.

## What else came out of it

Looking for what a server leaves behind over the years, two more things turned up, that no test had shown:

- **The server's own log had no limit.** It took 850 bytes for each check-in, which is 2 GB a day with 100,000 devices, and Docker keeps all of it unless told otherwise. A line for each check-in is only
  written on request now, and each part's log is limited to 100 MB.
- **The guide's daily backup never removed an old one.** `backup.sh` now looks after a folder: 30 days, and never fewer than the newest seven.

## The setup

- The standard stack from Docker Compose on the test machine in [README.md](README.md).
- For the clock: `libfaketime` in the database, the broker and nginx, and a server built with a `time.Now()` that the test can shift. The time that passes was real.
- Devices for the clock were `server/cmd/tgload`; for the restore, the firmware's connect sample on `native_sim`.

## What it doesn't show

- **A device with a clock of its own** that checks the server's certificate against it. What the server signs is good from two days before, which covers a server that starts up to 14 hours ahead.
- **Records that arrive while the clock is wrong.** They keep the wrong date.

## How to repeat it

`server/test/restore_drill.py` and `server/test/wrong_clock.py`, which run before every release, and `server/test/e2e_update.py` for the install from a release. The raw results are in
[`data/2026-12-26-wrong-clock.json`](data/2026-12-26-wrong-clock.json).
