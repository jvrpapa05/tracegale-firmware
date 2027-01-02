# Test reports

Each significant test of Tracegale has a report here, written so that anyone, engineer or not, can understand what was
tested and what the result means, and so that the results can be quoted.

Every report has the same parts:

- **The headline:** the result in plain words.
- **What was tested, and how.**
- **The setup:** the machine, the software versions, and the exact commit.
- **The results**, in full, with the raw data in [`data/`](data/).
- **What it doesn't show.** Quote a result with its limits; don't claim more than was measured.
- **How to repeat it**, so anyone can check.

| Date | Report | Headline |
|---|---|---|
| 2027-01-02 | [Devices are answered as soon as the database is back](2027-01-02-database-comes-back.md) | Up to 1.0.2, a connection that hangs could keep every device out after an outage of the database was over; 1.1.0 gives up on one after two seconds, and two tests hold that |
| 2027-01-02 | [A lost server comes back from the copy in a storage and the backup key](2027-01-02-lost-server.md) | With the installation, its settings and every local backup deleted, two files from a storage and the backup key brought back every device, account and setting; the test found two faults, both mended, and 2,200 hostile files of settings planted nothing |
| 2027-01-01 | [A power cut at the swap's last sector can leave a board dead](2027-01-01-cut-at-the-last-sector.md) | With MCUboot 2.5.2 as released and encrypted images, one moment of the swap is fatal; with a correction of one line, no cut does harm |
| 2026-12-30 | [People get their pages while ten thousand devices update](2026-12-30-people-first.md) | With 10,000 devices downloading at once over HTTPS, none of 3,148 pages failed, against 6% with 1.0.1, and the slowest took 1.2 seconds instead of 16; the devices were as fast, and the database worked a fifth less |
| 2026-12-30 | [Watching ten thousand devices update costs the devices nothing](2026-12-30-watching-a-fleet-update.md) | With the real percentage on 20 open pages, 10,000 devices updated as fast as before, in 2.0 minutes over HTTPS and 5.7 over MQTT; the database wrote no more, and used 18% more processor time over MQTT |
| 2026-12-29 | [The project comes back on an empty machine](2026-12-29-recovery-drill.md) | From its second copy alone, with about four minutes of commands: the history, the notes, the checks, the documentation and a running server; four things that the guide or its scripts lacked are mended |
| 2026-12-29 | [Three days of everything going wrong](2026-12-29-soak-test.md) | 98 simulated devices ran for 72 hours through 17,651 power cuts, a failing network and a failing server: 394,501 check-ins and 1,752 updates, with no wrong result, no silent device and no lost board |
| 2026-12-28 | [One command installs the server, on Linux and on Windows](2026-12-28-one-command-install.md) | One command and two answers set up a server on an empty machine in about a minute and a half, on five Linux systems, also at a plain IP address with a certificate that browsers trust; on a real Windows it came back 15 times out of 15 after its Linux was shut down |
| 2026-12-28 | [Tracegale on every board Zephyr supports, again](2026-12-28-board-survey.md) | 1,642 of 1,662 board configurations build the one line, as in November, after 13 that a release had broken were mended; a new check reads every board's options in two seconds |
| 2026-12-26 | [Alerts by email, and single sign-on](2026-12-26-alerts-and-sign-on.md) | An email reaches people a minute after a device counts as silent, once, also when the mail server had been down; whoever follows its link signs in at the company's own provider and lands on the device's page; the server that holds the fleet's keys has no way out itself |
| 2026-12-26 | [After a restore, and with a wrong clock](2026-12-26-restores-and-clocks.md) | A restored server takes back devices that its backup never knew; after a clock that was hours or years wrong, all 200 devices were answered within 10 seconds and nothing was lost, where a start eight hours ahead had shut out every device on MQTT for seven |
| 2026-12-26 | [Ten thousand devices update at once, even while they crash](2026-12-26-a-fleet-updates.md) | 10,000 devices that started an update within 5 seconds had it after 2.1 minutes over HTTPS and 5.0 over MQTT; when all of them crashed every 30 seconds, after 2.1 and 10.0 |
| 2026-12-26 | [Networks with IPv6 only](2026-12-26-ipv6.md) | A device enrolled, sent its crash and updated itself where there's nothing but IPv6, over HTTPS and MQTT; one with both kinds of address found the one that worked |
| 2026-12-25 | [A bad build crashes every device, and the fix still gets through](2026-12-25-crash-loops.md) | Boards that crashed 10 to 90 seconds after every start all got the update that mends them; on NB-IoT it took 19 minutes, where 30% of it had come in 25 before |
| 2026-12-25 | [Years of updates don't slow the pages down](2026-12-25-long-histories.md) | For 100,000 devices with a year of updates, the overview takes the database half a second, where it took 3 and more with every update; an issue that struck 100,000 times opens in under a tenth |
| 2026-12-25 | [The server's bad days: power cuts, dying parts and a full disk](2026-12-25-bad-days.md) | Of 62,000 messages that the server had acknowledged, none was lost and none stored twice; it was back by itself in 1 to 23 seconds |
| 2026-12-25 | [What a device costs in the field](2026-12-25-field-costs.md) | An hourly check-in uses 3.5 MB of data a month over HTTPS and 4.1 MB over MQTT, and writes nothing to flash |
| 2026-12-25 | [A whole fleet at once, over MQTT too](2026-12-25-whole-fleets.md) | 100,000 devices on MQTT checked in within two minutes on one six-core machine, with no message lost; before, 797 of only 2,000 got an answer; four faults that only a crowd can show are fixed |
| 2026-12-25 | [Fifteen bad networks, and a modem that hangs](2026-12-25-bad-networks.md) | Over every network simulated, from weak Wi-Fi to NB-IoT and a cellular modem that hangs, a device enrolled, sent its crash and updated itself; of 1,355 log records, none was lost or arrived twice |
| 2026-12-25 | [Damaged storage, full storage, and power cuts in the middle of a swap](2026-12-25-damaged-storage.md) | More than 1,200 devices with damaged flash all started, and the board came up after each of 534 power cuts in the middle of a swap; the tests found that an update could erase the image to go back to, now fixed |
| 2026-12-25 | [Security review before version 1](2026-12-25-security-review.md) | Eighteen weaknesses found and fixed, four of them of medium severity; none let a stranger in; the threat model is rewritten |
| 2026-12-25 | [The firmware's own tests pass without Zephyr](2026-12-25-without-zephyr.md) | 137 of the firmware's tests pass on Linux and on an emulated Cortex-M4 with no operating system, and an example device without Zephyr enrolled with a real server over HTTPS and MQTT |
| 2026-12-25 | [Tracegale holds up an application's loop for 8 ms at the most](2026-12-25-longest-step.md) | On Cortex-M3, M4 and M33 and on RISC-V, at 62.5 million instructions a second, the longest call took 8.3 ms and a whole check-in 9 to 16 ms, besides the time a chip needs to erase flash |
| 2026-12-24 | [An update survives a power cut after any of its steps](2026-12-24-engine-in-steps.md) | An application's own loop runs all of Tracegale in steps of 177 ms at the most, on flash that takes 85 ms to erase a page; the power cut, updates paused, or the memory taken by the application after each of 119 steps: the new firmware was installed every time |
| 2026-12-24 | [Every page in an eighth of a second, for 100,000 devices](2026-12-24-pages-at-100000-devices.md) | Nothing the web app asks the database takes over 122 ms with 100,000 devices and 36 million check-ins; two questions that took 7.4 and 2.7 s were rebuilt |
| 2026-12-24 | [One firmware, eleven versions of Zephyr](2026-12-24-eleven-zephyr-versions.md) | The same firmware passes its full check on Zephyr v3.7 and v4.1 to v4.5 and on the nRF Connect SDK v2.9 to v3.4; the five new versions passed their unit tests at once and failed end to end, which found a TLS memory setting that never connects |
| 2026-12-24 | [A server run from source moves to one-click updates with one command](2026-12-24-move-to-one-click-updates.md) | `install.sh --move` took over a server run from a copy of the repository, kept its devices, accounts and settings, and then updated with one click in 48 s; the test found and fixed a readable `.env` and a misleading Server page during updates |
| 2026-12-24 | [Cleaning up the firmware's options](2026-12-24-kconfig-cleanup.md) | Tracegale's first `menuconfig` page went from 39 entries to 15 with nothing renamed; every one of its 73 options is read by the code, and two unnecessary ones are gone |
| 2026-12-20 | [What machine the server needs, measured](2026-12-20-server-sizes.md) | 1 core and 1 GB, no swap, runs everything and checks in 10,000 devices within 30 s; 2 cores and 2 GB answered 100,000 over 2 minutes; building all images at once needed over 1 GB, now fixed |
| 2026-12-20 | [One click updates a server, and a bad release puts itself back](2026-12-20-one-click-update.md) | One click moved a server to the next release in 42 s with a backup first; a release that wouldn't start went back by itself in 16 s; a release signed with an unknown key was refused |
| 2026-12-17 | [A customer portal runs Tracegale through its API](2026-12-17-customer-api.md) | Another program signs up, manages and removes customers with no one in the web app, using a token that can't use any call that reaches a fleet |
| 2026-12-16 | [Feedback from a port to Arduino](2026-12-16-arduino-port-feedback.md) | A team wrote the device side again for a Teensy 4.1 without Zephyr, from the protocol document alone; six gaps they found are closed, and a portable C core waits until after 1.0 |
| 2026-12-16 | [Feedback from a cellular Teensy 4.1 product](2026-12-16-cellular-teensy-feedback.md) | Eight updates in a row over LTE on a Teensy 4.1; the team needed encrypted images and an end to a watchdog reset during an erase; both done, with 13 smaller points. A follow-up on 19 December about deploying from CI: four points, all done |
| 2026-12-15 | [Two developers' feedback on over-the-air updates](2026-12-15-developer-feedback-updates.md) | Updates worked first time on an ESP32-S2 and an nRF52840; the teams' reading found a wait that never ended on devices that restart often, and good images reverted on links that are usually off; both fixed, with 16 smaller points |
| 2026-11-23 | [Two developers' feedback on the firmware](2026-11-23-developer-feedback.md) | Two outside developers, on an ESP32-S2 and an nRF52840, found two defects, a fault in `tracegale status` on Espressif chips and TLS failing with the submodule setup; both fixed, with 19 smaller points |
| 2026-11-16 | [First integration on real hardware](2026-11-16-first-hardware-integration.md) | A production nRF52840 board checked in through its SIM7600G modem's own MQTT and TLS to the live server; 14 points of friction found, each fixed or recorded |
| 2026-11-16 | [Tracegale on every board Zephyr supports](2026-11-15-board-survey.md) | 1,642 of 1,662 board configurations build the one line, 178 build the whole stack; the survey found and fixed a random-number security gap |
| 2026-11-15 | [Two MQTT clients, measured](2026-11-15-mqtt-clients.md) | Tracegale's own 2.2 KB MQTT client, or Zephyr's library shared with the application; both pass the same end-to-end checks; devices now work behind name-routing proxies |
| 2026-11-15 | [1,000,000 devices on one server](2026-11-15-load-1m.md) | A million devices checking in hourly, 99% answered within 57 ms, on under one CPU thread and 450 MB; all of them back after an outage within 9 minutes |
| 2026-11-15 | [100,000 devices back online in 30 seconds](2026-11-15-load-100k.md) | All 100,000 checked in, none turned away, 99% answered within 230 ms, on a 6-core desktop processor |
| 2026-11-15 | [AI agents can use Tracegale](2026-11-15-agent-integration.md) | An MCP server lets agents set Tracegale up and read the fleet, read-only by default, never seeing a device's private key |
| 2026-11-15 | [600 million hostile inputs, no crash](2026-11-15-fuzzing.md) | Every parser of untrusted data, on the server and in the firmware, fuzzed: about 600 million inputs, no crash or memory error |
| 2026-11-15 | [Every server image scanned: no fixable vulnerability left](2026-11-15-image-scan.md) | Hundreds of known vulnerabilities in third-party base images fixed the same day; none with a fix remains in any image |
| 2026-11-15 | [Known vulnerabilities: found, fixed and deployed the same day](2026-11-15-vulnerability-scan.md) | One reachable vulnerability (a server crash in Go's HTTP server) and three unreachable ones, all fixed; scanned on every change since |
| 2026-11-15 | [Lose the server, restore it, and devices carry on](2026-11-15-restore-drill.md) | An encrypted backup restored onto a new install brings back everything, and devices reconnect with their own credentials |

## The test machine

Unless a report says otherwise, tests ran on one machine:

| | |
|---|---|
| CPU | AMD Ryzen 5 8500G: 6 cores, 12 threads, a desktop processor |
| Memory | 32 GB since December 2026; 16 GB for the November reports |
| Disk | 256 GB since December 2026; 128 GB before |
| System | Ubuntu 24.04 in an LXC container on Proxmox: Linux 7.0 since December 2026, 6.17 before |
| Docker | 29.1 |

The server and the load-generating tool ran on this same machine, so the tool's own work competed with the server's. A
server on a machine of its own does at least as well.
