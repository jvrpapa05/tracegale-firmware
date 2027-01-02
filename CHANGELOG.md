# Changelog

Tracegale's releases. Versions follow Semantic Versioning, and the firmware and the server share each version number. Through
every 1.x release the device protocol, the firmware's public API and Kconfig options, the admin API, upgrades and backups stay
compatible.

## 1.1.0 (2027-01-02)

A release of the server. Tracegale's firmware stays as it is.

- **Backups are in the web app.** The Server page has a Backups tab: how often, from every hour to once a day, at which hour and for how long they're kept, with the next one, the ones that are there, and a button for one right now. A choice that the disk has no room for is refused.
- **Each backup can be copied elsewhere by itself:** to AWS S3, Google Cloud Storage, Backblaze B2 or any other storage that speaks S3. The bucket and its key are typed in the web app and tried before they're saved. The copies are encrypted, and the key only has to be able to write, so whoever breaks into the server can neither read nor delete them. Storage in your own network has to be allowed on the machine first. [The guide](server/internal/admin/help/15-backups.md) has the steps for each, and for storage that doesn't speak S3.
- **A restore brings the server's settings back too,** from the copy beside the backup. Those that decide what runs on the machine aren't taken from a storage, where
  someone else could have put them: you're shown them instead.
- **An email when a new version is out,** if you tick the box on the Server page. Nothing installs itself.
- **You choose how full the disk may be** before the server's email comes: 70, 80, 90 or 95%. A second one comes when it's nearly full.
- **Devices are answered as soon as the database is back,** after a full disk for example. Until now they could be told to come back later for up to two minutes more, while the web app already worked. They lost nothing. [The report](docs/reports/2027-01-02-database-comes-back.md).

## 1.0.2 (2027-01-02)

A release of the server. Tracegale's firmware stays as it is, and so does the API's form. There's a warning for encrypted updates.

- **The web app answers while a whole fleet updates.** With 10,000 devices downloading at once over HTTPS, 6% of the pages said "The database isn't answering". People now have connections to the database of their own, which no device can take, and the server writes how far the downloads are once a second instead of once for each device. [Measured](docs/reports/2026-12-30-people-first.md): none of 3,148 pages failed, the devices were as fast as before, and the database worked a fifth less.
- **The front page says which versions are supported,** of Zephyr and of the nRF Connect SDK, and links to the first steps, the supported boards, the firmware and tools, and the server's licence.
- **If you encrypt your updates, correct MCUboot before you build it for a product.** With swap using offset, a power cut at the last sector of a device's first
  encrypted update leaves it dead until someone connects a cable. The fault is in MCUboot up to 2.5.2. [The guide](docs/firmware/README.md#encrypted-images)
  has the correction, one line, as a patch, and [the report](docs/reports/2027-01-01-cut-at-the-last-sector.md) has the details.

## 1.0.1 (2026-12-30)

A release of the server's web app. Nothing changes for firmware, or in the API's form.

- **A download shows its real percentage,** such as 47%, on the rollout's page, the device's and in the side panel, with a small bar. It used to go in steps of ten. The database still gets only the tenths, so [a whole fleet updates as fast as before](docs/reports/2026-12-30-watching-a-fleet-update.md). `downloaded` in the API is now exact too.
- **The side panel updates itself,** like the page beside it. A list of the newest check-ins goes on while it's open: the new ones appear at the top. A form that's being filled in is left alone.
- **The front page's story stays in place while it plays,** and each part of it appears when its turn comes.
- **The server has an inbox,** a tab on the Server page for what its administrators should know: a setting to change, a backup that's late, a full disk, an email that didn't go, unknown devices or a new version. Each is one line, which opens in the side panel with what to do, also straight from the overview, and goes away by itself once it's put right. The menu shows how many wait. Until now such a warning was cut off on the overview, and led to a page that didn't mention it.
- **"2 more" on the overview opens the rest** of what needs you. It used to be only a number.
- **A server installed on a VPS no longer warns about its own installer's setting,** `TRACEGALE_TRUSTED_PROXY`. It was harmless there: the web app is only reachable through the HTTPS in front of it.
- **"Developed by PHITES Embedded Research and Development on Engineering" is a link** to https://innotech.ph, on the front page and at the foot of the others.
- **The recovery of the project itself was tried** on an empty machine: [the report](docs/reports/2026-12-29-recovery-drill.md).

## 1.0.0 (2026-12-30)

The first stable release: a self-hosted fleet platform for Zephyr firmware. From now on, every 1.x version works with what you build on this one: the device protocol, the firmware's functions and options, the server's API, upgrades and backups.

What to do to move from rc.43: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

### What's in it

- **One line to turn on:** `CONFIG_TRACEGALE=y`, over the network your application already has: Ethernet, Wi-Fi or cellular, with HTTPS or MQTT.
- **Crash reports** with the function, file and line, on Arm Cortex-M, RISC-V and Xtensa, grouped into issues. A crash is kept until the device can send it.
- **Over-the-air updates** through MCUboot: downloads that go on where they stopped, staged rollouts, and a new version that has to prove itself or the old one comes back.
- **Metrics and logs,** the ones that Zephyr has and your own, kept while a device is offline, with dashboards.
- **Alerts by email,** for silent devices, crashes and failing updates.
- **Enrollment:** devices make their own keys and get their own certificates on first boot.
- **Organizations, projects and roles,** an audit log, limited API tokens and single sign-on.
- **A server that looks after itself:** one command installs it, one click updates it, and it backs itself up every night, encrypted.
- **Supported:** Zephyr v3.7 and v4.1 to v4.5, and the nRF Connect SDK v2.9 to v3.4.

The firmware and the tools are open source, under Apache-2.0. The server is source-available: free for personal use, schools, charities, public institutions and small companies, and paid for bigger ones.

### Tested

- [Three days of everything going wrong](docs/reports/2026-12-29-soak-test.md): 98 simulated devices through 17,651 power cuts, a failing network and a failing server, with no wrong result.
- The other results, with their data, are in [docs/reports/](docs/reports/). What hasn't been tried on real hardware yet, such as a bad update that goes back by itself, is in the [known limits](docs/firmware/known-limits.md).

### New since rc.43

- **No domain name yet? The VPS's IP address will do.** The web app opens at `https://<your-ip>`, with a certificate that browsers trust. One command adds a name later, and devices you have go on with the IP address.
- **The VPS guide starts with securing the server:** updates, a key in place of a password, and what you see at each step.
- **The nightly backup runs on small systems too,** such as Ubuntu 26.04's, which come without `cron`. The installer adds it.
- **The foot of each page just says "Live".** Pages change as soon as something arrives, so the clock there is gone. When the connection is lost, it says since when and why.
- **The installers say what each answer does,** and on Windows you can change it by running the same command again.
- **The installer's questions work with Ubuntu 26.04's new `sudo`.** The first one used to hang there.

## 1.0.0-rc.43 (2026-12-28)

What to do to move from rc.42: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **One command installs the server,** on Linux or Windows. It asks one or two questions, installs what's missing, and ends with a web address and a code for the first account.
- **A guide for a VPS:** every step from an empty rented server to a web address with HTTPS.
- **Fewer companies use the server for free.** The limit is now fewer than 10 people and under 3,000,000 Philippine pesos of revenue a year, down from 100 people and
  1,000,000 US dollars. Bigger companies can try it for a month. Personal use, schools, charities and public institutions stay free, and versions you already have keep their terms.
- **Commands pasted after `./install.sh`, `./backup.sh` or `./upgrade.sh` are no longer swallowed** by the script before them.
- **The server's log no longer shows an error when someone leaves a page before it has loaded.** It looked like a database in trouble.

## 1.0.0-rc.42 (2026-12-28)

What to do to move from rc.41: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **Tracegale builds again on 13 boards** with Microchip SAM and PIC32CX chips, on Zephyr v4.5. The build stopped with "Dependency loop", since rc.2. Building Tracegale for every board Zephyr
  supports found it, and a new check now reads the options of all boards at once, on every supported version, before each release.
- **A device that checks in every 5 to 10 seconds** no longer has some of its metrics reports put off. Nothing was lost, but its values came later than they should.
- **The server's log says once an hour that a device sends too often,** and how many messages it refused, instead of a line for each message.
- **The list of boards is new,** built with Zephyr v4.5.1, and some image sizes in it are corrected.

## 1.0.0-rc.41 (2026-12-27)

What to do to move from rc.40: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **The menu no longer covers the page.** In a window that's half a screen wide, or on a tablet, opening it moves the page aside, and it stays open until you close it. On a phone it slides over the
  page, which is dimmed meanwhile.
- **A little movement.** The menu and side panels slide, another page fades in, a button gives way when it's pressed, and what has just arrived is tinted for a moment. It's short, and there's none for
  someone whose system asks for less.
- **Show more on a device's page.** The list of what happened goes on in place, 100 rows at a time.
- **Check-ins no longer push logs out of that list.** For a device that checks in every few seconds, it showed a few minutes and hardly any logs.
- **Time lines of long periods are faster** for devices that check in often.
- **The guide to logs shows how to name the parts of your firmware,** also when a part has several files.

## 1.0.0-rc.40 (2026-12-27)

What to do to move from rc.39: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **Pages change without loading again.** A link, a filter or a form changes only what's different on the page. Back and Forward work as always.
- **The address stays the same** while you move or zoom a time line. Loading the page again keeps the time you were looking at.
- **Logs are in two columns on a phone:** time and module, then device and message.
- **API tokens that do only what they're for.** For each one you choose what it may read and change, in which projects, and when it ends. Tokens you already have keep working, with full access; your
  account page shows which they are.
- **The API reference says which access each call needs,** and a refused call says what's missing.

## 1.0.0-rc.39 (2026-12-27)

What to do to move from rc.38: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **The web app is made for phones too.** What's known of a device, a release or a rollout is one list, with every name at the left and every value on the same line down the page. It
  was spread over the screen, each row beginning somewhere else.
- **Tables fold on a phone.** Each row becomes a short list of names and values, where a table went past the right edge before.
- **Everything fits,** from the narrowest phone to a computer: tabs, filters and the list of devices no longer hide their last part. On a tablet, the menu is behind a button until there's room for it.
- **The times above a time line no longer run into "now".**

## 1.0.0-rc.38 (2026-12-27)

What to do to move from rc.37: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **The server has a new licence.** It's free for personal use, for schools, charities and public institutions, and for companies with fewer than 100 people and under
  1,000,000 US dollars of revenue a year. Bigger companies need a commercial licence from PHITES, and so does anyone who sells Tracegale or hosts it for others as a business. The server has no
  licence key and never locks anyone out. Earlier versions keep the licence they came with. The firmware and the tools stay open source, under Apache-2.0.
- **The documentation is in the server,** in the version that runs, with search and a dark mode, and works without internet. **Help** leads there.
- **A menu in groups:** Fleet, Health, Firmware and Administration. Each can be folded.
- **A new front page:** the login, and what Tracegale does, told by one device's morning.
- **Email in one short form.** The port follows the encryption, and an address in `<` and `>` is no longer needed.
- **An update of the server is in front of the page,** which can't be used until it's done. You see it from the next update on.
- **Your projects' short names are on your account page** and beside a new token, for every member. A script that names a project its account hasn't got is told so.
- **A guide to write your own upload tool,** with a program that Tracegale's tests run. For AI coding agents, the documentation site has an index, `llms.txt`, and every page as plain text.
- **A finished rollout stays under Complete** when the next one starts. It went back to those under way, marked Overtaken, as if two had been started.
- **A logo.**

## 1.0.0-rc.37 (2026-12-27)

What to do to move from rc.36: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **"What's new" on the Server page is easy to read.** It showed the raw text, with asterisks.
- **A tidier Version section.** What's running and what's available are side by side. An update that went well pops up once, and no longer leaves a green box.
- **A server that has never looked for updates says so.** It called its version the newest.

## 1.0.0-rc.36 (2026-12-27)

What to do to move from rc.35: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **Time lines and charts zoom and move, as a map does.** Drag one to see earlier times. Scroll on a time line to zoom, or hold Ctrl and scroll on a chart, whose page still has to
  scroll. On a phone, use one finger and two. The address says what's shown, so a link to it shows the same, and the usual periods are a click away.
- **Limits for each organization:** how many devices, members and projects it may have, and how much storage for its firmware and symbol files. A server administrator sets them under
  **Organizations**, or your portal through the API. A device over the limit is told to try again later, and those there already go on as before.
- **A release and its symbol file in one form.** The second is optional. A symbol file of another build is refused there and then, and nothing is uploaded.
- **A new key without approval, for 8 hours.** For a board on your desk that loses its key with every USB upload: an administrator switches it on in the device's settings, for this
  one device.
- **Two more ways for an update to fail,** for devices that can tell: `wrong_signing_key`, an image signed with a key that the device doesn't trust, and `cannot_decrypt`, one that's
  encrypted for another key. The web app says what to do about each. Tracegale's own firmware still says that the bootloader didn't start it.
- **An update of the server shows a bar from 0 to 100%,** and what it's doing right now, such as which part it downloads. You see it from the next update on, since the version
  you update from draws that page.
- **Charts count by the clock on your wall.** A column is an hour, a day or a week from its beginning, and no longer starts at the minute you looked.

## 1.0.0-rc.35 (2026-12-26)

What to do to move from rc.34: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **Alerts by email.** Hear when a device goes silent, crashes in a new way, fails an update, or when a metric passes a limit, for the whole fleet or one cohort. Things that go
  wrong together are in one email, another says when it's over, and nothing is told twice. The server has one of its own: for its disk, its backups and its load.
  Set up your SMTP server under **Server**, try it out with one button, then open **Alerts**.
- **Your own dashboards.** Put the charts that you want to see together on one page: metrics of the whole fleet, of one cohort or of single devices, the devices with the weakest
  batteries, crashes, updates, versions. Every chart on the Metrics pages has a button that adds it. The API reads and writes a dashboard as one piece of JSON.
- **Charts of a metric by cohort,** beside those by firmware.
- **Updates shows the next step.** The dark button is **Upload a release**. Once a release is there that nobody has rolled out, it's listed as ready, with **Roll out** beside it.
- **A button that you press says that it's at work,** and doesn't send its form twice. What went well pops up at the top right for a few seconds. A problem stays in the page.
- **Less JSON.** It was on nine kinds of page. Now it's only where a device sent something: check-ins, metric reports and log records. A check-in shows its bytes too. The API still has
  everything.
- **"Checked in 14 times" opens the fourteen,** each with what it brought and how long it took to come. A wait much longer than usual stands out. In the side panel, **Back** leads from
  one check-in back to the list.
- Fixed: **one-click updates never worked for someone who isn't root.** The updater couldn't read the settings of whoever had installed the server. It said that nothing was changed, at every try.
- **One-click updates from a registry that asks for a login.** The Server page says how to give the updater one.
- Fixed: **single sign-on couldn't reach the provider in any installation.** The server has no way out of its network, on purpose, and it was only ever tested without that network.
  Now a container of its own, `outside`, passes sign-ons on to your provider and sends email. It has none of the server's keys, and connects to nothing else.
- Fixed: **a link from an email or a chat led to the login page, though you were signed in.** Now it opens its page. If you have to log in first, you land there too, and
  not on the overview. A link to something in another project of yours offers to go there.
- **The API reference explains each field of a request** that isn't clear from its name.
- **The Server page says when the MQTT broker isn't connected.**

## 1.0.0-rc.34 (2026-12-26)

What to do to move from rc.33: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- Fixed: **nobody could upload a release in the web app since rc.26.** It said "Name the hardware this image is for", whatever hardware you chose. The page had the file above the other
  fields, and the server only read what came before the file. Uploads by API and CI weren't affected. A real browser uploads a release and a symbol file before every release now.
- **Pages say who can do what you can't.** To someone who isn't an administrator, the page of signing keys looked empty. The same goes for deploy tokens, enrollment keys and symbol files.

## 1.0.0-rc.33 (2026-12-26)

What to do to move from rc.32: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **Devices that were added after the last backup can come back after a restore.** The restored server doesn't know them, and refused them for good, though it made
  their certificates. It now lists them under **Server**, **Unknown devices**, and an administrator takes them back, one by one or all at once. The API can too.
- **A restore no longer brings a rollout back to life that you had ended since the backup.** All rollouts wait after a restore, and one button resumes the ones still
  wanted. Old logins end too. [What was done after the backup](docs/server/README.md#what-was-done-after-the-backup).
- Fixed: **a server that started with its clock hours ahead could refuse devices for hours after the clock was set right.** That happens with a hardware clock on
  local time. What the server had signed meanwhile wasn't good yet: the MQTT broker refused every device, and HTTPS the ones just added. After a start in the year
  2000, as with an empty battery, the broker refused everyone for a day.
- Fixed: **a clock set far ahead by mistake deleted every old record** at the next hourly clean-up. Now nothing goes for a day, and the overview says why.
- Fixed: **the server's own log grew without a limit,** by about 850 bytes for each check-in. With 100,000 devices, that's 2 GB a day. It no longer has a line for every
  check-in, unless `TRACEGALE_LOG_LEVEL` is `debug`, and Docker keeps the newest 100 MB of each part's log. A line that comes thousands of times, as in an overload, is
  written 20 times in 10 seconds, and then how many more there were.
- **`backup.sh` looks after a folder:** `./backup.sh /var/backups/tracegale` writes a new backup there, with a copy of `.env`, and removes those older than 30 days. The
  newest seven always stay. [Back up](docs/server/README.md#each-backup).
- **Tested on networks with IPv6 only,** as many cellular ones are, over HTTPS and MQTT, updates included. The firmware needed no change. [IPv6](docs/firmware/README.md#ipv6), and
  [the report](docs/reports/2026-12-26-ipv6.md).
- Fixed: **a large fleet that keeps crashing hardly got the update that mends it.** All of it downloaded at once, and hardly any download came to its end between two crashes. Of
  10,000 devices that crashed every 30 seconds, it had reached 73 over HTTPS and none over MQTT after 12 minutes. Now such devices take turns while
  there's too much to do, and all have it after 2.1 minutes over HTTPS and 10.0 over MQTT. [The report](docs/reports/2026-12-26-a-fleet-updates.md).
- Fixed: **over MQTT, messages got lost while thousands of devices downloaded at once,** and each of those devices waited half a minute for nothing.
- **Updates for many devices at once take less from the server.** 10,000 devices that start within 5 seconds are done after 2.1 minutes over HTTPS and
  5.0 over MQTT, where it was 4.3 and 7.5.
- **The Server page says how busy the MQTT broker is,** and so does `tracegale_mqtt_broker_busy_ratio` for Prometheus.
- Fixed: **a device that was cut off in four crash reports couldn't send another for up to a week.** The oldest unfinished one makes room now.
- Fixed: **a version whose devices had all been silent for a day had no line on the overview.**
- Fixed: **a rollout's bar never looked finished,** and could hide its failures when they were few among many.
- **Symbol files show how many devices run their build,** and one button deletes those that no device runs, once they're over 30 days old. The API has it too. They could only
  go one by one, and nothing said which ones were still needed.

## 1.0.0-rc.32 (2026-12-26)

What to do to move from rc.31: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **A device that keeps crashing gets the update that mends it.** A bad build can crash every device that runs it, seconds after each start. After a crash, a waiting
  update now comes before the other reports, and its download goes on from the very byte where the crash cut it off. An emulated board on NB-IoT that crashed every
  45 seconds was mended in 19 minutes. Before, it had 30% of its update after 25. Your application can help: `tracegale_crashes_in_a_row()` tells it to start
  only what the network needs. [A way out of a crash loop](docs/firmware/README.md#a-way-out-of-a-crash-loop), and [the report](docs/reports/2026-12-25-crash-loops.md).
- Fixed: **the overview and Updates got slower with every update that a fleet had ever had.** The database counted every device of every rollout, each time a page
  opened. With 100,000 devices and a year of updates, the overview took 3 seconds, and a page gives up after 5. Now it takes half a second, however long the history is.
  [The report](docs/reports/2026-12-25-long-histories.md).
- Fixed: **a release's own page called a rollout "Running" that a newer one had overtaken.**
- Fixed: **"Start a rollout" on an old release's page could offer another release.** This happened with 200 newer ones.
- **Every list goes to its end.** Issues, crashes, symbol files, releases and ended rollouts stopped at the newest 200, and the counts did too. They come in pages now, and
  the search on Issues looks through all of them.
- **The API gives whole lists as well,** with `limit` and `before`, as it already did for devices and logs: issues, crashes, symbol files, releases and rollouts. `q` searches the issues.
  The AI tools can ask for the newest few, so answers stay short.
- **Crashes that can't be read are listed by build,** with what each needs and how many devices it's about. They were listed one by one, so a build without its symbol file filled the page.
- **CI's clean-up of old releases sees all of them,** however many there are.
- Fixed: **an application that stored credentials, or erased them, as the first thing in `main()` got an error** when Tracegale ran on its own thread.
- **The guide has a second setting for slow links.** Zephyr gives up a connection after 3 seconds, which can be too short on NB-IoT and 2G. The log now names the setting
  when this happens. [Cellular](docs/firmware/README.md#cellular).

## 1.0.0-rc.31 (2026-12-25)

What to do to move from rc.30: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- Fixed: **a fleet on MQTT lost messages when many devices came back at once.** The broker kept only a few dozen messages for the server,
  and threw the rest away without telling anyone, so those devices waited 30 seconds for nothing. Of 2,000 devices that came back within 10
  seconds, 797 got an answer. Now all do, and so do 100,000 within two minutes. HTTPS never had this.
  [The report](docs/reports/2026-12-25-whole-fleets.md) has the figures, now for crashes and updates too.
- Fixed: **devices that enrolled over MQTT at the same time kept each other from it on slow links,** since they share an identity until they have
  their own. With a round trip of a second, as on NB-IoT, 13 of 100 were in after five minutes. Now all 100 are after 32 seconds.
- Fixed: **the web app took you for logged out whenever the database was away for a moment,** as during every upgrade. It says so now, and an open page goes on by itself.
- Fixed: **charts by day cut the days at midnight UTC.** For anyone elsewhere, a crash early in the morning counted as yesterday's, or one late in the evening as
  tomorrow's. A day now starts at your own midnight, and has 23 or 25 hours where the clocks change.
- Fixed: **backups refused the keys that age makes since version 1.4,** which start with `age1pq1`, and which our own guide leads to. They take
  both kinds now, and `backup-key` makes the new one, which a quantum computer can't break either.
- **A check-in over MQTT takes a third less time on a slow link:** 0.7 seconds instead of 1.1 with a round trip of 200 ms, so a cellular radio is
  on for less. The first message no longer waits for the broker. This is with Tracegale's own MQTT client; Zephyr's library can't do it.
- **A server that's too busy says when to come back, and devices now wait that long,** instead of trying again after 5 seconds.
- **A new kind of crash is read first.** After a bad update, thousands of devices can send the same crash, and one that was different waited
  behind them all, for hours. The Issues page now counts the ones being read, and lists only those that need someone.
- **Tracegale is now checked on Zephyr v4.5.1 and v4.4.3, and on the nRF Connect SDK v3.4.3. Move to them:** Zephyr v4.5.1 fixes over 40
  security issues, whose details become public from 27 December.
- **The server's bad days are tested before every release:** the machine loses power, a part dies, the disk fills up, all while a thousand devices check in. Of 62,000
  messages that the server had acknowledged, none was lost and none stored twice, and it always came back by itself. [The report](docs/reports/2026-12-25-bad-days.md).
- **New installs notice a failing disk.** The database keeps a checksum with every page, so wrong data shows as an error and doesn't end up in your backups.
  [How to turn it on](docs/server/README.md#on-a-bad-day) in an older install.
- **The guide says what a device costs in the field:** an hourly check-in uses 3.5 MB of data a month over HTTPS and 4.1 MB over MQTT, and writes nothing to flash.
  [The report](docs/reports/2026-12-25-field-costs.md). It also corrects what an update costs: 1.7 times the image's size in pieces of 1 KB, and 1.3 times in pieces of 4 KB.
- **Every release is now tested with everything happening at once:** hundreds of devices check in, crash, update and enroll over both links while
  people use the web view and the API, on a server built to stop at the first data race. Then every check-in, log record, crash and update is
  counted: each must be there exactly once.
- **The firmware is read by a static analyzer** before every release, which follows the paths through each function. It found one thing: the program that checks a port
  would crash on a wrong build ID instead of saying so.
- **Tested across 49.7 days of uptime,** when a clock that counts milliseconds in 32 bits starts over: every check-in comes on time.
- **Newer parts in the server:** Mosquitto 2.0.23, which fixes possible crashes over a device's certificate, newer base images, and Go modules,
  one of which had five security fixes for single sign-on.
- **After a restart of the broker, the server is back within a second.** It took up to 13, and devices that checked in meanwhile waited in vain.
- **What version 1 promises to keep is now held by a check.** An application that builds with 1.0 builds with every 1.x, a 1.x server answers
  every 1.x device, and the API and the server's settings only gain. All 1,434 names behind that are on a list, and a change that
  drops or alters one doesn't get through.
- **The API's reference says what a request must have,** field by field, and so does `openapi.json`, for clients made from it. The server is
  tested against it. A rollout without a `release_id` now gets an answer that says so, rather than "no such release".

## 1.0.0-rc.30 (2026-12-25)

What to do to move from rc.29: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **A security review of everything, before version 1.** Eighteen weaknesses found and fixed. None let a stranger in.
  [The report](docs/reports/2026-12-25-security-review.md) lists them all, and the [threat model](docs/security/threat-model.md) is
  rewritten. The ones to know of:
  - **The CI script sends its token nowhere else.** Behind a login gate, a redirect took the deploy token along to the gate.
  - **A server that's been broken into can't hold up your application** by never ending an answer, nor keep a crash's upload going.
  - **Projects can't touch each other's symbol files** any more, not even with the same build.
  - **One device, or one leaked enrollment token, can't fill the server:** 50 crashes a day for each device, and 10,000 new devices a day
    for each key. Both are settings.
  - **Accounts:** the 10,000 most common passwords are refused, wrong tries count wherever they're made, and single sign-on lasts 12
    hours at most.
- **Tracegale looks after an image that another updater put on trial,** such as the first one with Tracegale. It keeps it after a check-in
  that works, or brings the old image back. The code for that in the guide is gone: you don't need it any more.
- Fixed: **an update could erase the image to go back to,** when a check-in found one while such an image was still on trial. In MCUboot's
  default mode, that update didn't start either.
- **Whatever a fault leaves in a device's storage, the device starts, and updates go on.** More than 1,200 devices with damaged flash, full
  storage, and 534 power cuts in the middle of a swap of two images: [the report](docs/reports/2026-12-25-damaged-storage.md). That's how
  the fault above was found.
- **Every image of the server carries the licences of all it holds,** in `/usr/share/licenses`: each package with its licence and where its source is,
  and the full texts. A package that comes in without one stops the build.

## 1.0.0-rc.29 (2026-12-25)

What to do to move from rc.28: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- Fixed: **a device on a cellular modem could get stuck, its updates included.** Once its logs filled a message of 1 KB, that message never
  left the device: without Ethernet or Wi-Fi, Zephyr has too few buffers for its TCP to send it. Logs, and the update after them, then
  waited until the device restarted. Tracegale now asks for enough, and the build stops if the application sets too few.
- **Nothing a device reports can hold back its update any more.** When a crash, metrics or logs lose the connection, the device connects again
  for the update, in the same check-in. The next time, that report goes after the others, so it can't keep them from the server either.
  Before, a crash that never got through kept a device from the update that would have repaired it.
- **The log says when there's no network yet.** It used to suggest that TLS couldn't load the credentials.
- **The guide has a section on cellular links:** two of Zephyr's defaults that lose data or send it twice, with what each costs, and how an
  application notices a modem that hangs.
- **Every release is now tested over bad networks and through a cellular modem.** Emulated boards enroll, check in, crash and update over
  weak Wi-Fi, LTE-M, 2G and NB-IoT, with lost, late, repeated and damaged packets, while the network goes dead or gives them another
  address. Two do so through Zephyr's own modem driver and a simulated modem, which loses its signal, drops the call and hangs in the
  middle of the update. [The report](docs/reports/2026-12-25-bad-networks.md) has the figures.
- **The sizes in the documents are now the measured ones.** Some were from an old release.

## 1.0.0-rc.28 (2026-12-25)

What to do to move from rc.27: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **Your application can hear what happened.** `tracegale_get_event()` tells it of a check-in, a failure and its reason, a crash report that
  arrived, an update that's ready or over, enrolling, and waiting for approval. Read late, nothing overflows: each kind keeps its
  newest and counts the rest. It takes 72 bytes of flash and 4 of RAM in an application that doesn't use it.
- **Tracegale also runs without Zephyr:** on another RTOS, with no operating system, or on Linux. You write the few functions it needs, in
  `tracegale/port.h`: a clock, storage and a TLS connection, and more for updates and crash reports. The source is the same as on
  Zephyr, and the firmware's own tests now also run on Linux and on an emulated Cortex-M4 with no operating system. The new guide has the
  steps, and an example device for Linux. It takes 14 KB of flash and 6.7 KB of RAM on a Cortex-M4 for check-ins, metrics and logs.
- **Check a connection of your own.** `tracegale test link` tries it on the device, against your server: every byte value, the largest message,
  several connections in a row, and a CA that isn't your server's. It finds a modem that never verifies the server, with which
  everything else seems to work. It's in builds with `CONFIG_TRACEGALE_SHELL_TEST`.
- **The test server can be someone else's.** `spec_server.py --impostor` answers with a certificate for another name, from another CA, or that
  one of your devices has, and your device must refuse all three. Every build of Tracegale's own TLS is now tested with them.
- **The guide has a page on running Tracegale:** from your own loop, one check-in at a time, or by itself.
- The firmware's tests also run as on a device that has been up for 49.7 days, when a clock of 32 bits in milliseconds starts over.
- Fixed: **`tracegale hide` could show a piece of the private key.** It had the shell show stars, but when a log message came in the middle of
  a line, Zephyr's shell printed that line again in full. It now shows nothing at all. The [upgrade
  notes](docs/firmware/upgrading.md) say who should look at their terminals.
- Fixed: on Zephyr v4.5, a device could be busy for up to half a second, or 30 seconds with Zephyr's MQTT library, when a server hung up
  without a TLS goodbye. It took a socket that doesn't report that by itself, as with a network module that does TCP itself. In
  Zephyr's simulator the device hung for good, which is how the new soak test found it in its first hour.
- Fixed: on Zephyr v3.7 and the nRF Connect SDK v2.9, a build with `CONFIG_TRACEGALE_SHELL_TEST` stopped with a compiler error.
- Certificates from `make_creds.py`, for tests, say whether they're for a server or a device, as a real server's do.

## 1.0.0-rc.27 (2026-12-25)

What to do to move from rc.26: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **`tracegale_run_engine()` no longer holds up your loop.** Each call takes one short step: a message sent, a reply read, a page of
  flash erased. Nothing in it waits for the network. In rc.25 and rc.26 a whole check-in ran inside the call, and with an update
  that could be minutes. The longest step, on flash that takes 85 ms to erase a page, was 177 ms in the tests, and `longest step`
  in `tracegale status` says what it is on your device.
- **A small thread connects,** since a TLS handshake takes seconds on a small chip. It runs only while connecting, at the lowest
  priority, and isn't in the build of an application that never calls the engine. `CONFIG_TRACEGALE_CONNECT_BLOCKING=y` does
  without it.
- **Running Tracegale from your own loop is now the recommended way,** and the guide starts with it.
  `samples/connect/overlay-own-loop.conf` shows it.
- **Connections that never wait.** A connection of your own can provide `tg_link_get()` instead of `tg_transport_get()`, whose calls
  return at once. `tg_transport` stays, unchanged.
- **Erasing or provisioning a device takes effect at once.** It ends an attempt that's under way, where it used to wait for its
  end, which during an update could be minutes.
- **Less stack, a little more of the rest:** Tracegale's own thread has 1,816 bytes of stack left at its deepest on a 64 KB Cortex-M3,
  where it had 1,624. The firmware takes 1.3 to 1.6 KB more flash and 229 bytes more RAM over HTTPS, 1.8 to 2 KB and 290 bytes over
  MQTT, and up to 0.5 KB and 239 bytes more for updates.
- `tracegale connect` in the shell works in an application that runs the engine itself. It used to refuse without Tracegale's thread.
- Fixed: after another thread's `tracegale_check_in()`, a loop that called `tracegale_run_engine()` meanwhile was never woken again.
- Fixed: updates paused, or one given up, just as its download ended. Tracegale could still write the request to install it at the
  end of the slot, or report the image as damaged once the application had used the slot. Now a power cut, a pause and giving up
  are each tested after every single step of an update.
- The reader of the server's HTTP responses is fuzzed too, like the MQTT client. Both are stopped at every point where a reply can
  pause, and must give the same result.

## 1.0.0-rc.26 (2026-12-24)

What to do to move from rc.25: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **A new look for the web app.** One light sheet beside a slim rail, without cards, and about half the words: explanations moved
  into Help, one click from each page's title.
- **Each device's day on one line.** The Overview and the device list show the last 24 hours, or 7 or 30 days, with a tick for each
  check-in, a dot for a crash, a pill for an update, and dots where a device was silent. Above 20 devices, a line stands for
  everything on one firmware version, and devices in trouble are listed below.
- **Needs you:** the Overview lists what wants a person, the most pressing first, such as a rollout that paused itself, a full disk, an
  unread issue, or a device gone silent.
- **A device's page shows its check-ins, free memory and logs on one time axis,** with a line through all three at each crash,
  above everything it did, by day.
- **Made for thousands of devices.** The device list pages, sorts by trouble, and filters by state, firmware and cohort on the
  server. "Find a device" and the API used to reach only the 1,000 newest; they now reach every one. `GET /api/v1/devices`
  takes `limit` and `after`, and `GET /api/v1/rollouts/<id>` takes `state`, `limit` and `offset`.
- **Quick at 100,000 devices:** nothing a page asks the database takes over an eighth of a second there. The crash-free share used to
  read every check-in of two weeks, which at that size took longer than a page waits. Each hour's check-ins are now counted once,
  soon after it ends. After the upgrade the server counts the last 30 days in the background, which takes it seconds, or about a
  minute and a half with 100,000 devices.
- **A rollout's page draws its progress:** installs over time up to all it reaches, where devices failed, and its devices by state.
- **Forms open beside their list:** starting a rollout, uploading a release, adding a device or an account, revoking and deleting.
- **Charts keep their text readable at any width,** and pointing at one reads the time and every value.
- **No more Pause button** at the bottom of each page. Pages still update themselves, and the account menu can turn that off.
- **Server has a page of its figures:** disk, memory, CPU, messages, the last backup and the database, which were on the Overview.
- **Everything about one record, beside its list.** In the web app, a check-in, log record, crash or audit event opens in a panel
  on the right, and the list stays where it was. Devices, rollouts and releases have a button at the end of their row for it; their
  names open their pages as before. A panel can be downloaded as JSON, or opened as a page with an address to send to someone.
- **What a check-in brought.** A check-in's panel shows what the device sent, exactly as it arrived, what changed since the
  check-in before, and the crashes, metric reports and logs that came with it. The server keeps what each check-in sent, with the
  IP address it came from, for 14 days: `TRACEGALE_CHECKIN_DETAIL_RETENTION_DAYS`.
- **The API gives each of these on its own:** one device, a device's check-ins and one of them, one log record, one metric report,
  one audit event, and a device's progress in a rollout.

## 1.0.0-rc.25 (2026-12-24)

What to do to move from rc.24: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **`tracegale_run_engine()`: Tracegale's schedule, run from your own loop.** It makes a check-in when one is due and returns
  the milliseconds until it should be called again. It keeps the same schedule as Tracegale's own thread: the interval,
  backoff with jitter after failures, and nothing while the link is down. `tracegale_set_wake_handler()` names a function
  Tracegale calls when it should run sooner, such as after `tracegale_connect_now()` or when the link comes up. Tracegale's own
  thread is now a loop around the same call. In this release the check-in still runs inside the call.
- **Tidier Kconfig.** In `menuconfig`, Tracegale's first page went from 39 entries to 15: three menus (Check-ins, Server and
  connection, Enrollment on first boot), and every feature's settings under its switch. The stack size and priority of
  Tracegale's thread appear only with the thread. `CONFIG_TRACEGALE_METRICS_CPU` and `CONFIG_TRACEGALE_METRICS_NET` are
  removed: those metrics are reported whenever the application keeps the statistics.
- **Checked on more versions:** Zephyr v4.1, v4.2 and v4.3, and the nRF Connect SDK v3.0 and v3.1, beside the six before.
  Each of the eleven now gets the unit tests and the end-to-end tests on the simulator before each release, and Zephyr v4.1
  and later also the emulated 64 KB Arm board. Zephyr v4.0 isn't checked.
- `CONFIG_TRACEGALE_NET_WAKE` also works without Tracegale's thread, calling the wake handler when the network comes back.
- `tracegale_check_in()` without Tracegale's thread now keeps to its timeout while another call's check-in is under way.
- The build warns when Mbed TLS 3, in Zephyr v3.7 and v4.1 to v4.3, has its own heap set under 14,000 bytes. Tests found
  every handshake failed with 12,000 there, while Mbed TLS 4 works in 12,000.
- One description everywhere: open-source, self-hosted fleet management for Zephyr devices: crash reports, over-the-air
  updates, metrics and logs. It's on the server's sign-in and setup pages too.
- **A server started from a copy of the repository moves to one-click updates** with `./install.sh --move <its server folder>`,
  run in an unpacked release bundle. It checks the release suits the database, fetches the images first, takes a backup, keeps
  every device, account and setting, and starts the old server again if the release doesn't start. The server guide explains
  installing from a bundle, under Upgrade.
- **The project switcher switches as soon as you choose a project,** without the Switch button. With the keyboard, arrow
  keys move through the list and Enter switches, so moving through it never jumps to another project by surprise.
- **Keep me signed in:** a tick box on the sign-in page keeps that browser signed in for 30 days, rather than 12 hours. It
  counts for single sign-on too. Logging out, changing the password and disabling the account still end it at once, and the
  Account page can log out every other browser.
- **Plainer pages:** a record's facts are labelled fields, not words in a sentence. A rollout's page lists its hardware,
  cohort and share as fields, where its subtitle wrote them into one sentence in three styles. The same goes for new devices,
  deploy tokens, metrics, projects and the delete and revoke pages. Callout headings sit on their own line.
- **Delete a revoked enrollment key:** an administrator can now take a revoked key off the list, from its page or with
  `DELETE /api/v1/enrollment-keys/<id>`. Devices it enrolled keep working, and the audit log keeps its history.
- Test stacks build their images under their own tags (`TRACEGALE_IMAGE_TAG`), so testing on the machine that runs a server
  from a copy of the repository never retags the images that server runs.
- `install.sh` keeps the server folder's `.env` readable only by its owner. It used to leave it readable by everyone on the
  machine after it set a value. It holds no secrets, but it should stay private.
- Right after a one-click update, while the updater replaces itself, the Server page says the updater isn't answering and
  that the page comes back by itself. It used to say, for those few seconds, that the server was built from source.

## 1.0.0-rc.24 (2026-12-24)

What to do to move from rc.23: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **Mute by priority:** `tracegale_mute(TRACEGALE_PRIORITY_HIGH)` holds back metrics and logs, for example on a costly link,
  while check-ins, crash reports and updates go on; `tracegale mute` in the shell does the same.
- **Recommended for products: check in from your own code.** The guides now show `CONFIG_TRACEGALE_AUTOSTART=n` with a
  `tracegale_check_in()` loop as the way to use Tracegale in a product, so each check-in can be seen, logged and debugged in the
  application's code. The one line alone still works, with Tracegale's own thread, and stays the quickest way to try it.
- Inside the firmware, each feature that talks to the server is now a service the core runs in turn, rather than code in the
  core. Nothing changes on the wire. A failure's log line now reads, for example, `Metrics not finished: error 6 (timeout)`.
- Fixed: a build without Tracegale's thread and with the default shell stack warned that `link_refused` was unused.

## 1.0.0-rc.23 (2026-12-21)

What to do to move from rc.22: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **Enrollment on the nRF91 series.** The modem makes the device's key pair itself (`AT%KEYGEN`), so its private key never
  leaves the modem, and the build needs no elliptic curve code; the enrollment key's claim goes in a second security tag,
  `CONFIG_TRACEGALE_CLAIM_SEC_TAG`, emptied once the device has its certificate. It costs 5,224 bytes of flash and 896 bytes
  of RAM on the nRF9151 DK. Built with the nRF Connect SDK and tested against a stand-in modem; not yet run on a real one.
- **The nRF91 series goes offline by itself to change credentials.** The modem takes them only while LTE is off, so
  Tracegale takes it offline for a moment (`AT+CFUN=4`) when something must change, then back to the mode it was in;
  provisioning by hand no longer needs the AT shell steps. An application that manages LTE itself defines
  `tracegale_modem_offline()` to do it its own way.

## 1.0.0-rc.22 (2026-12-21)

What to do to move from rc.21: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **Crash reports on Xtensa ESP32 chips** (the ESP32, ESP32-S2 and ESP32-S3): on by default, and the server decodes them into
  a full backtrace with every register. Xtensa keeps a caller's registers in register windows, which a coredump doesn't
  hold, so the decoder walks the stack the way Zephyr's own console backtrace does and uses GDB only to name each address;
  the decoder image is unchanged. Tested end to end on emulated ESP32 and ESP32-S3 chips: a crash at the shell, kept
  through the restart, decoded.
- **Fixed: Tracegale on the ESP32, ESP32-S2 and ESP32-S3 faulted at boot.** The build ID's note was the first thing in the
  read-only data, which made the whole section a note, and Espressif's image tool left it out of the image. The ESP32-C3
  and C6 weren't affected. The firmware checks now build both chips and fail if it happens again.
- **LTE Cat 1 bis, on the nRF93M1 DK**: Tracegale builds for it with Zephyr v4.5's own cellular driver, PPP over the module's
  UART, so TLS, enrollment and the device's key stay on the board's nRF54L15. The firmware checks build it, with and without
  enrollment. Not yet run on a live network.
- A check-in in a device's Logs tab names its number as its check-in ID, rather than "message".

## 1.0.0-rc.21 (2026-12-20)

What to do to move from rc.20: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- The device protocol has a formal specification: Tracegale Device Protocol 1, in the style of other device protocols'
  specifications. It has a section for each message with its fields and an annotated example, every rule in MUST and
  SHOULD, timing and retries in one chapter, security considerations, conformance and the protocol's revision history. It's
  on the docs site under Reference, Protocol, Specification, and as a PDF beside it. Its examples are generated from the test
  vectors and its tables are checked against the wire tool's, so it can't drift from what devices and the server do.

## 1.0.0-rc.20 (2026-12-20)

What to do to move from rc.19: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- A device's Logs tab shows its check-ins between its log records, newest first: when each arrived, on the server's clock,
  how long after the one before, and its message ID. It shows which records came in with which check-in, and a device that
  has gone quiet. The overview's latest logs stay records only.
- Where a device was last seen, its page and the device list give the time of day beside the words: "4 minutes ago ·
  9:27 PM", with the date when it wasn't today.

## 1.0.0-rc.19 (2026-12-20)

What to do to move from rc.18: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- A download falls back to 1 KB pieces when a larger piece never arrives. Some networks, a roaming IoT SIM among them, carry
  the first part of a large reply and then nothing, so every download stopped at its first piece. If no full-size piece has
  come whole since the restart and one times out, the device asks for 1 KB pieces from then on, reconnects once and goes on
  in the same check-in. A restart, as after every update, tries full-size pieces again. Applications that shrank Tracegale's
  requests themselves can drop that code.
- The MQTT broker's settings and access rules belong to the group it runs as, so Mosquitto no longer warns that a later
  version will refuse them.

## 1.0.0-rc.18 (2026-12-20)

What to do to move from rc.17: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- A rollout [pauses itself](docs/firmware/known-limits.md) once a set number of devices have failed its update: 5 by default
  on the web form, never unless asked through the API (`pause_after_failures`) or the deploy action (`pause-after-failures`).
- Log records waiting on the device are kept through a crash, a watchdog or a software reset, so the lines just before a
  crash reach the server after the restart, under the boot they came from. They stay in RAM that a reset leaves alone;
  `CONFIG_TRACEGALE_LOGS_KEEP=n` turns it off. Each record now holds its module's name, a few more bytes of the buffer.
- The server's web view has a new look: a dark teal sidebar, ivory cards, new fonts and icons. Nothing moved.
- Server: the MQTT broker refuses a revoked device at the handshake, and pushes it off if it's connected.
- Downloads over HTTPS keep 4 requests in flight, as over MQTT, and HTTPS builds are about 9.5 KB smaller: Tracegale
  reads and writes HTTP/1.1 itself rather than with Zephyr's HTTP client. An application that uses that client must now
  turn on `CONFIG_HTTP_CLIENT` itself.

## 1.0.0-rc.17 (2026-12-20)

What to do to move from rc.16: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- [Deploying from CI](docs/firmware/ci.md): keeping a built-in enrollment token safe, deploying only new versions, and an example that skips the deploy until the server is set up.
- What Tracegale doesn't do yet, and what to do meanwhile, on one page kept current with each release:
  [docs/firmware/known-limits.md](docs/firmware/known-limits.md).
- Prometheus gets the last backup's time, `tracegale_last_backup_timestamp_seconds`, for an alert when it's over a day old.
- The server repository's changelog is now this one; its own had stopped at 0.9.0.
- Symbol files can be deleted, on the Symbol files page or with `DELETE /api/v1/symbols/<build ID>`. Crashes already decoded
  keep their backtraces.
- The firmware's code hasn't changed, apart from its version number.

## 1.0.0-rc.16 (2026-12-20)

What to do to move from rc.15: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- The server's machine sizes are measured: 1 core and 1 GB runs everything, and 2 cores and 2 GB answered 100,000 devices
  checking in over 2 minutes. Installing and upgrading build the images one at a time, so 1 GB is enough.

## 1.0.0-rc.15 (2026-12-19)

What to do to move from rc.14: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- Issues can be archived, and come back by themselves when a device crashes that way again. Unread issues are in bold.
- The device list shows each device's cohort, and filters by it.
- A rollout every device has installed is marked Complete, and keeps updating devices that join later.
- Server administrators see the server's disk, database, last backup and load on the overview.
- The firmware's code hasn't changed, apart from its version number.

## 1.0.0-rc.14 (2026-12-19)

What to do to move from rc.13: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- A **Server** page, for server administrators, says which version runs and how the server upgrades.
- **Keys and tokens** is a tab on **Updates**, listing the project's signing keys and deploy tokens.
- The firmware's code hasn't changed, apart from its version number.

## 1.0.0-rc.13 (2026-12-19)

What to do to move from rc.12: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **CI uploads symbol files.** A deploy token can upload the build's ELF file, so crashes from CI's builds are decoded; the deploy
  action has an `elf` input.
- **A login gate in front of the server** is named as such by the deploy script, instead of failing with `KeyError`.
- **Updates is easier to read**: tabs, ten to a page, and rollouts a newer one overtook are marked and ended with one button.
  Starting a rollout in the web app ends the earlier ones it replaces, as CI does.
- **Who uploaded it, and how**: releases, rollouts, symbol files and signing keys show a `Web`, `API` or `CI` tag with the name.
- The CI guide says any address that reaches the admin API will do, and how to use the actions from a git submodule.
- The firmware's code hasn't changed, apart from its version number.

## 1.0.0-rc.12 (2026-12-19)

What to do to move from rc.11: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **A deploy token's cohorts are ticked, not typed.** The form lists the project's cohorts, each with its number of devices, so a
  mistyped cohort can no longer make a token that reaches nothing. The server and the API refuse a cohort no device has, and the API's
  answer lists the cohorts there are. Tokens made before keep working.
- The firmware's code hasn't changed, apart from its version number.

## 1.0.0-rc.11 (2026-12-17)

What to do to move from rc.10: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **An API for managing customers.** Another service, such as a customer portal, can add, rename and delete organizations and projects,
  and add, change and remove members. [How to sign up a customer](docs/server/api.md#sign-up-a-customer).
- **Service tokens** for such a service. They manage every organization, can't use any call that reaches a fleet, and expire.
- **An API reference** with all 59 calls, each with its inputs, an example and its answer, and an OpenAPI file to generate a client from.
  Until now the calls were spread over the server guide. Tests keep both in step with the server.
- **Rename and delete organizations and projects** in the web app too. One that still has devices can't be deleted.
- **Fixed:** adding an organization with a short name that was taken left the organization behind without a project. Now nothing is made.
- The firmware's code hasn't changed, apart from its version number.

## 1.0.0-rc.10 (2026-12-16)

What to do to move from rc.9: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

For people who write their own device code, after [a team's port to Arduino](docs/reports/2026-12-16-arduino-port-feedback.md):

- **A test server for whole conversations.** `tools/wire/spec_server.py` now handles enrollment, with or without approval, and can drop
  the connection, damage a piece, end a rollout or say it's busy. `tools/wire/make_creds.py` makes its credentials.
  [How to use them](docs/protocol/README.md#check-your-own-device-code).
- **Four files build without Zephyr:** `wire.c`, `der.c`, `sha256.c` and `identity.c`. `tg_identity_from_cert()` has a header of its
  own, `tracegale/identity.h`, and `wire.h` has every error and update outcome.
- **The protocol document** gives the largest image piece, 4,096 bytes, and has test vectors for enrollment.
- **Corrected:** it said not to retry after `not_authorized` until the next boot. Tracegale's firmware has always tried again, waiting
  up to an hour, and that's what it says now.
- **The build file's format is stable** through 1.x, so other tools can read `tracegale.conf`.

## 1.0.0-rc.9 (2026-12-16)

What to do to move from rc.8: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **The documentation is rewritten:** shorter pages, with steps, tables, tabs and details that open, on the docs site and in the
  web app's Help. The site has a new look, with a page to start from in each section.
- **Fixed on the docs site:** steps parted by a picture or a code block were all numbered 1.
- **Corrected:** operators can download coredumps too, not only administrators; disabling an account takes a server administrator;
  and the porting guide's sizes were out of date.
- The firmware's code hasn't changed, apart from its version number.

## 1.0.0-rc.8 (2026-12-16)

What to do to move from rc.7: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **Removed: `CONFIG_TRACEGALE_CRASH_REBOOT_LOG`,** which came in rc.7. Tracegale still doesn't wait for a USB console after a
  crash; there's just no setting for it.
- **Docs:** notes about one modem model left the firmware guide.

## 1.0.0-rc.7 (2026-12-16)

What to do to move from rc.6: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **Encrypted images.** Updates work with images encrypted for MCUboot (`SB_CONFIG_BOOT_ENCRYPTION`), which used to turn them off.
  Upload `zephyr.signed.encrypted.bin`. The server checks the version and the signature, and says **Encrypted** on the release's
  page, since only the device can check the contents. [How to set it up](docs/firmware/README.md#encrypted-images).
- **A watchdog could reset the device at the end of a download,** on chips whose interrupts are off while flash erases, such as
  NXP's i.MX RT, because the whole rest of the slot was erased in one go. Now only its end is, where MCUboot's request goes.
- **`CONFIG_TRACEGALE_OTA_REQUIRED=y`** fails a build whose updates are off for any reason. Turn it on for products.
- **A lost connection while sending metrics or logs no longer stops the update check.**
- **`checkins_answered`** in `tracegale_get_status()` counts the check-ins the server answered, which tells one from an enrollment.
- **A planned restart no longer waits for a USB console** that nobody has open, and a crash doesn't either:
  `CONFIG_TRACEGALE_CRASH_REBOOT_LOG`, off on USB consoles.
- **Fixed:** a planned restart showed as "CPU lockup" on NXP chips that have one flag for both.
- **Fixed:** two `set-value failure` errors in the log at every start, for `tracegale/ota_erased` and `tracegale/ota_head`.
- **Docs:** moving from another updater, with a trial for the first image; settings that made downloads over a modem three times
  faster; modems that can't check a server's host name; what `exchange()` may send twice; and, in the setup steps, to check what
  your firmware logs before turning Tracegale on.
- **Server:** a crash from calling a null pointer says so, and names the caller, instead of an unrelated function at address 0.
- **Server:** a 32-bit register with its top bit set no longer shows extra digits.

## 1.0.0-rc.6 (2026-12-16)

What to do to move from rc.5: [docs/firmware/upgrading.md](docs/firmware/upgrading.md). Nothing in firmware.

- **Server:** an administrator can delete a revoked device. One that enrolled stays blocked from enrolling again unless the
  administrator allows it. Revoked devices leave the main device list.
- **Server:** every page of the web app updates by itself, including rollouts and their download percentages.
- **Server:** times in the web app are in your own time zone, on a 12-hour clock. The API stays in UTC.
- **Server:** uploading a release offers the hardware names your devices report to choose from.
- **Server:** the form that starts a rollout begins at 100% of the matching devices, instead of 10%.
- [The firmware guide](docs/firmware/README.md#enrollment) says what a deleted device does, and how to reuse its board.

## 1.0.0-rc.5 (2026-12-15)

What to do to move from rc.4: [docs/firmware/upgrading.md](docs/firmware/upgrading.md). Nothing in firmware.

- **Deploying from CI.** Two GitHub Actions, `actions/deploy` and `actions/status`, upload each build and roll it out to a
  cohort of test devices, such as a hardware-in-the-loop bench, with a deploy token: a server credential that belongs to a
  project, reaches only the cohorts it names, does nothing but work with releases and rollouts, and expires. Neither action
  waits for devices: your tests decide what a pass is. A workflow to copy is `actions/examples/tracegale-deploy.yml`, and
  [Deploying from CI](docs/firmware/ci.md) explains the setup, with a checklist for fitting the workflow to your firmware.
- **Server:** deploy tokens, `"replace": true` when starting a rollout, and the server's certificate authority to download
  from the web app.

## 1.0.0-rc.4 (2026-12-15)

What to do to move from rc.3: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).

- **Faster updates over MQTT.** A download keeps several requests in flight (`CONFIG_TRACEGALE_OTA_WINDOW`, 4 by default)
  instead of waiting for each reply, so on a link whose round trip sets the rate it's up to about 4 times faster. Replies
  may come in any order; the slot is still written in order, so a download continues after a power cut as before. Over
  HTTPS pieces still go one at a time.
- **The shell can no longer change the server or credentials by default.** `tracegale server`, `cred`, `commit` and `erase`
  need `CONFIG_TRACEGALE_SHELL_PROVISION=y`, since the shell has no login. `status`, `hide`, `enroll` and the rest stay.
  The samples turn it on.
- **Updates are off in a build whose MCUboot has its public development key,** which would run any image signed with it.
  The build warns, and still succeeds; set your own key and updates turn on.
- **`status`'s "last message"** stays the check-in's when there was nothing to update, as without updates.

### For custom transports

- `struct tg_transport` has two more optional members, `send()` and `receive()`. With them, a download keeps several
  requests in flight; without them, nothing changes.

## 1.0.0-rc.3 (2026-12-15)

What to do to move from rc.2: [docs/firmware/upgrading.md](docs/firmware/upgrading.md).


Fixes from two developers' reports: an ESP32-S2 with Wi-Fi and MQTT, and an nRF52840 whose SIMCom SIM7600 modem is a custom
transport. Thank you to both.

- **`tracegale status` no longer faults on Espressif chips.** The build ID sat at its flash offset, which those chips can't
  read; it's now with the read-only data, which they map.
- **TLS no longer fails with a 512-byte Mbed TLS heap.** Wherever Tracegale's Kconfig came after Mbed TLS's, as with the
  submodule method in the setup guide, Zephyr's default size of 512 bytes won, and every connection failed with only
  "error 3, detail 22". Mbed TLS now stays on the C library's heap, as without Tracegale, unless that heap is missing or
  small, so adding Tracegale no longer changes TLS for the rest of the application. A build whose Mbed TLS heap is under
  12,000 bytes stops with what to set.
- **`tracegale commit` loads the credentials as TLS will**, and refuses ones Mbed TLS can't use, with its error code.
- **`tracegale hide`** shows what's typed as stars until `commit`, so a private key or token stays out of the terminal's
  scroll-back.
- **`tracegale_check_in()`** returns `-TRACEGALE_ERR_NOT_PROVISIONED` at once on a device with nothing to connect with, and
  joins an attempt already under way rather than making a second straight after. The shell's `checkin` and `connect`
  refuse while the application says its link is down.
- **The reset cause** is read early in boot, before `main()`. `tracegale_reset_cause()` gives the application the bits,
  `tracegale_set_reset_cause()` takes its own reading, and `CONFIG_TRACEGALE_RESET_REASON_CLEAR=n` leaves the hardware's
  alone. On Nordic's chips, a power-on reset, which sets no bit, reports as power on.
- **Logs:** `CONFIG_TRACEGALE_LOGS_EXCLUDE` leaves modules out; `CONFIG_TRACEGALE_LOGS_MESSAGES_PER_CHECK_IN` sets the limit,
  eight before.
- **Messages:** the first failure to connect after a start is logged at info level; `status` names the error and the reset
  reason; [errors.md](docs/firmware/errors.md) lists the common details, such as 22 for credentials TLS couldn't load.
- **Crash reports default on only on Cortex-M and RISC-V,** where they're tested and the server decodes them; Xtensa's it
  can't.
- **Documentation:** what the one line changes in a build; checking in only when asked (`CONFIG_TRACEGALE_AUTOSTART=n`); RAM
  on Wi-Fi chips, including `CONFIG_MBEDTLS_SSL_IN_CONTENT_LEN=4096`.

### Over-the-air updates

From the same two developers, after their first updates on hardware, which worked the first time on both boards.

- **The wait after a failed update ends on a device that restarts often.** It counted only time without a restart, so a
  device that restarts more often than the wait lasts never took an update again. It's now running time added up across
  restarts.
- **A good image is no longer reverted on a link that's usually off.** With `CONFIG_TRACEGALE_LINK_UP_AT_BOOT=n`, the
  trial counts from when the application first has the link. Without Tracegale's thread, stored state is loaded before
  `main()` (`CONFIG_TRACEGALE_LOAD_AT_BOOT`), so the trial starts at boot rather than at the first check-in.
- **The slot is erased as the download goes,** 32 KB at a time (`CONFIG_TRACEGALE_OTA_ERASE_STEP`), rather than all of it
  first, and other threads run between pages and while the image is hashed at boot.
- **Sharing the slot with another updater:** `tracegale_update_pause(true)` returns once no write is in flight, and nothing
  more is written; `tracegale_update_abandon()` gives the slot up; a download that finds the slot rewritten starts over.
- **Progress:** a log line at each tenth of the image, and `tracegale_update_progress()` for each piece.
  `CONFIG_TRACEGALE_OTA_BYTES_PER_CHECK_IN` spreads a download over check-ins.
- **The restart to revert** is asked for again every minute while the application puts it off.
- **Shell:** without Tracegale's thread, `tracegale connect` says it does nothing, and `tracegale checkin` runs on the
  shell's thread where its stack allows.
- **Size:** about 2 KB more flash and 117 bytes more RAM for updates.
- **Documentation:** how long an update takes and what changes it, the signing-key setup with the submodule method, stack
  during an update, and which file to upload from the nRF Connect SDK.

### For custom transports

- A message and its reply are up to `CONFIG_TRACEGALE_MAX_MESSAGE` bytes, whose default is 1024 with updates on; the
  transport's buffers must follow it. During an update the transport's thread also writes flash and hashes the image.
- `struct tg_transport` has an optional last member, `int (*erase)(void)`, called when the device is erased, to remove
  credentials the link keeps of its own. A transport defined with designated initializers needs no change.
- `bool tracegale_provisioned(void)` says whether the device has a server and credentials, loading them first if needed.
- Tracegale's own credential backends (`tg_cred_*`) are never called with a custom transport.
- The transport runs on Tracegale's thread, `CONFIG_TRACEGALE_STACK_SIZE` (2048 bytes by default with a custom transport),
  or on the caller's with `CONFIG_TRACEGALE_AUTOSTART=n`.

## 1.0.0-rc.2 (2026-11-17)

Fixes from the first integration on real hardware, an nRF52840 board with a SIMCom SIM7600G modem.

- **Enrollment: devices add themselves.** Built with an enrollment key's file (`tracegale.conf` from the server's web app),
  a device makes its own key pair on first boot, which never leaves it, asks for its certificate, and checks in. The token
  is built in (`CONFIG_TRACEGALE_ENROLL_TOKEN`) or typed once (`tracegale enroll <token> [serial]`). Over HTTPS and MQTT,
  with Tracegale's TLS or a custom transport; not yet with the nRF91 series' modem.
- **The port follows the binding:** `tracegale server <host>` without a port takes the HTTPS or MQTT one, and a device given
  the other binding's port warns at `tracegale commit`.
- **`tracegale commit` checks the credentials:** each must be one whole DER element, and the key must belong to the
  certificate; it returns error 12 otherwise.
- **A link that's usually off:** `tracegale_link_set()`, `tracegale_check_in()` and `CONFIG_TRACEGALE_LINK_UP_AT_BOOT`.
- `CONFIG_TRACEGALE_CRASH_REBOOT` is off with the nRF Connect SDK's `CONFIG_RESET_ON_FATAL_ERROR`, which used to fail to link.
- `tracegale_set_serial()`, and a sample custom transport, `samples/custom_link`.

### For custom transports

- **Include `<tracegale/transport.h>`,** the public contract, in place of Tracegale's internal headers.
- **`TG_IDENTITY_MAX` is 39, up from 36**, to fit an enrolled device's identity. A transport that sized MQTT topic buffers
  from it gets three more bytes by recompiling; one that hard-coded 36 must grow its buffers.
- `CONFIG_TRACEGALE_BINDING_MQTT=y` for a transport that speaks the MQTT binding, so the device takes the MQTT port.
- `enum tracegale_state` has `TRACEGALE_STATE_WAITING_FOR_LINK` at its end; `enum tracegale_error` has 15,
  `TRACEGALE_ERR_WAITING_FOR_APPROVAL`.

## 1.0.0-rc.1 (2026-11-16)

A release candidate for 1.0.0, to be tested on real hardware. Supported: Zephyr v4.5, v4.4 and v3.7 (LTS), and the nRF
Connect SDK v3.4, v3.3 and v2.9.

## 0.9.0

The first public release, ahead of 1.0.

### Firmware (a Zephyr module, Apache-2.0)

- **One line to turn on:** `CONFIG_TRACEGALE=y`. It uses the application's own network, never turns networking on, and is
  given its server and credentials at runtime, never at build time.
- **Crash reports:** the crashing thread's stack and registers, kept in RAM through the reset, and in settings storage if the
  device can't report at once, sent at the next check-in, on Arm Cortex-M and RISC-V.
- **Over-the-air updates** through MCUboot, which sysbuild sets up with ECDSA signatures by itself: resumable downloads,
  downgrades refused, development keys refused, a trial run with automatic rollback.
- **Metrics** (memory, stacks, CPU, data use, check-in time, and the application's own) and **logs** from Zephyr's logging,
  sent with check-ins and kept while offline.
- **HTTPS or MQTT**, over Ethernet, Wi-Fi or cellular, through Zephyr's own drivers, or Nordic's modem library on the nRF91
  series, whose modem does TLS and keeps the credentials.
- **Supported:** Zephyr v4.5, v4.4 and v3.7 (LTS), and the nRF Connect SDK v3.4.
- A shell to provision and inspect a device, and a documented code for every error.

### Tested

The firmware's parsers of what a server sends were fuzzed with sanitizers, about 530 million inputs without a crash; the
reports are in [docs/reports/](docs/reports/).

### Known limits

- Not yet run on real hardware; tested on emulators and in builds for real boards.
- Crash decoding on Arm Cortex-M and RISC-V only; Xtensa crashes are captured but not yet decoded.
- On Zephyr v3.7, backtraces show only the crashing function and its caller.
- Device certificates can't be rotated remotely yet.
