# Upgrading Tracegale
<!-- icon: lucide/circle-arrow-up -->
<!-- summary: What to change and check when you move from one version to the next. -->

Find the version you're on, and read upwards from there: every section, oldest first. [CHANGELOG.md](../../CHANGELOG.md) lists everything
that changed; this page has only what you need to do or check.

## How to move to a version

1. Point your workspace at its tag:

<!-- tabs -->

#### West

Set `revision` to the tag on Tracegale's project in `west.yml`, then:

```sh
west update
```

#### Git submodule

Then commit the submodule.

```sh
git -C modules/tracegale fetch --tags
git -C modules/tracegale checkout <tag>
```

<!-- /tabs -->

2. Build from scratch, since defaults change between versions:

```sh
west build -p always -b <board> <app>
```

3. Upgrade the server, before or after the devices. It takes a backup first, and migrates the database by itself:

```sh
server/upgrade.sh <version> <backup folder>
```

> Devices and servers of different versions work together within 1.x. A feature that needs both appears once both are upgraded.

## From 1.0.2 to 1.1.0

Nothing in Tracegale's firmware changed, so devices can stay on 1.0.0. The server's database is upgraded by itself.

- [ ] **Look at the new Backups tab** on the Server page. The server now makes its own backups, every night until you choose otherwise, into the same folder as before
- [ ] **Set up a copy elsewhere:** [the steps](../../server/internal/admin/help/15-backups.md#copy-elsewhere)
- [ ] The installer's line in `crontab` can stay or go. If it stays, there's one backup more each night

## From 1.0.1 to 1.0.2

Nothing in Tracegale's firmware changed, and the database stays the same. Only the server is new, so devices can stay on 1.0.0.

**If you encrypt your updates,** correct MCUboot before you program more boards: [one line](README.md#encrypted-images). MCUboot can't be updated over the air, so boards
that are out keep theirs. There, avoid cutting the power during their first encrypted update.

## From 1.0.0 to 1.0.1

Nothing in the firmware changed, the database stays the same, and there's nothing to do. Only the server's web app is new, so devices can stay on 1.0.0.

## From 1.0.0-rc.43 to 1.0.0

Nothing in the firmware changed, the database stays the same, and there's nothing to do. Devices with a release candidate go on as they are, and can be updated whenever it suits you.

From here on, a name that you build on stays until 2.0: functions, options, the API's calls and the server's settings.

## From 1.0.0-rc.42 to 1.0.0-rc.43

Nothing in the firmware changed, and the database stays the same.

| If you | Then |
|---|---|
| Work for a company with 10 people or more, or with 3,000,000 Philippine pesos of revenue a year or more | You need a commercial licence for the server from this version on, after a free trial of less than 32 days. Write to vince@innotech.ph. Nothing stops working meanwhile |

## From 1.0.0-rc.41 to 1.0.0-rc.42

Nothing to change. If your build stopped with "Dependency loop" and named `HWINFO`, it works again.

## From 1.0.0-rc.40 to 1.0.0-rc.41

Nothing in the firmware or the database changed, and there's nothing to do.

## From 1.0.0-rc.39 to 1.0.0-rc.40

Nothing in the firmware changed. The database gets a new version by itself, in seconds.

API tokens you already have keep their full access. To limit one, make a new token on your account page with only the access it needs, put it where the old one is used, and
revoke the old one.

## From 1.0.0-rc.38 to 1.0.0-rc.39

Only the server's web app changed. There's nothing to do.

## From 1.0.0-rc.37 to 1.0.0-rc.38

Nothing in the firmware changed, and the database stays the same.

| If you | Then |
|---|---|
| Work for a company with 100 people or more, or with 1,000,000 US dollars of revenue a year or more | You need a commercial licence for the server from this version on. Write to vince@innotech.ph. Nothing stops working meanwhile |
| Sell Tracegale, or host it for others as a business | You need a commercial licence too, whatever your size |
| Have bookmarks to the server's Help pages | They lead to the documentation in the server |

## From 1.0.0-rc.36 to 1.0.0-rc.37

Only the server's web app changed. There's nothing to do.

## From 1.0.0-rc.35 to 1.0.0-rc.36

The database moves to version 28, so going back to rc.35 afterwards needs the backup that the upgrade makes. Nothing in the firmware's behaviour changed.

| If you | Then |
|---|---|
| Wrote device code of your own | It may report the update outcomes 10, `wrong_signing_key`, and 11, `cannot_decrypt`. An older server shows only the number |
| Give organizations to customers | Limits are off until you set them |

## From 1.0.0-rc.34 to 1.0.0-rc.35

Only the server changed. The database moves to version 26, so going back to rc.34 afterwards needs the backup that the upgrade makes.

| If you | Then |
|---|---|
| Want an email when something's wrong | Set up your SMTP server under **Server**, then open **Alerts** |
| Use single sign-on | It works now. If you had given the server a network of its own for it, in a `compose.override.yaml`, take that away again |

Charts by cohort start with the upgrade. What devices reported before counts as "No cohort".

## From 1.0.0-rc.33 to 1.0.0-rc.34

Only the server changed, and there's nothing to do. **If releases couldn't be uploaded in the web app,** they can now.

## From 1.0.0-rc.32 to 1.0.0-rc.33

Only the server changed. The database moves to version 24, so going back to rc.32 afterwards needs the backup that the upgrade makes.

**If the Server page lists unknown devices and you never restored a backup,** they were deleted before this version, and still ask. Refuse them there.

**If a crontab line backs up your server,** see whether anything removes the old files. `backup.sh <folder>` now does: [Each backup](../server/README.md#each-backup).

**If something of yours reads the server's log for check-ins,** set `TRACEGALE_LOG_LEVEL=debug` in `server/.env`. The web app and the API have them too.

## From 1.0.0-rc.31 to 1.0.0-rc.32

**Firmware**

| If your application | Then |
|---|---|
| Has an NB-IoT or 2G link through Zephyr's own TCP | Set `CONFIG_NET_SOCKETS_CONNECT_TIMEOUT=15000`: [Cellular](README.md#cellular) |
| Could crash soon after its start | Have it start less after a few crashes in a row: [A way out of a crash loop](README.md#a-way-out-of-a-crash-loop) |
| Runs without Zephyr | Add `firmware/port/src/tg_row.c` to the build. If RAM can outlive a restart, define `TRACEGALE_PORT_NOINIT` |

**Server:** nothing to change. The database moves to version 23, so going back to rc.31 afterwards needs the backup that the upgrade makes.

## From 1.0.0-rc.30 to 1.0.0-rc.31

**Firmware**

| If your application | Then |
|---|---|
| Is on Zephyr v4.5.0 or v4.4.2, or the nRF Connect SDK v3.4.2 | Move to v4.5.1, v4.4.3 or v3.4.3. Zephyr v4.5.1 fixes over 40 security issues. The versions before still work |
| Uses MQTT | Update the devices. The new server takes the old firmware's messages too, but the old firmware can't enroll in a crowd |

**Server:** nothing to change. The database moves to version 22, so going back to rc.30 afterwards needs the backup that the upgrade makes.
Three things to know:

- **A new backup key is one long line,** about 2,000 characters, that starts with `age1pq1`. The one you have keeps working. To move to the new
  kind, make a new key and put its public half in `.env`, and keep the old key for as long as you keep the old backups.
- A program that starts rollouts gets 400 rather than 404 when it leaves out `release_id`.
- To have your server notice a failing disk, turn on the database's checksums, once: [On a bad day](../server/README.md#on-a-bad-day). New installs have them.

## From 1.0.0-rc.29 to 1.0.0-rc.30

**Firmware**

| If your application | Then |
|---|---|
| Has `first_image_trial()` from the guide, for the first image with Tracegale | Delete it. Tracegale does the same by itself, and the old code steps aside for it |
| Runs without Zephyr, with updates | `tg_port_confirmed()` must be true for an image that was never on trial, such as the first one. Tracegale now takes any other for one on trial |
| Has another updater too, with a rule of its own for keeping an image | Set `CONFIG_TRACEGALE_OTA_CONFIRM=n`, and confirm images in your own code, Tracegale's updates included. `CONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S` is how long that may take, or 0 for as long as you like. Until now, Tracegale left that updater's images alone |

**CI**

- **Use `actions/deploy@v1.0.0-rc.30`** and `actions/status` of the same version. If your server is behind a login gate, make a new deploy
  token and revoke the old one: until now, the gate's redirect got it.

**Server:** the database stays at version 21.

| If you | Then |
|---|---|
| Enroll more than 10,000 devices a day with one key | Raise `TRACEGALE_ENROLL_MAX_PER_KEY_DAY` first |
| Have a device that crashes more than 50 times a day | It keeps the newest crash, and sends it the next day. `TRACEGALE_CRASHES_MAX_PER_DEVICE_DAY` raises the limit |
| Log in with single sign-on | You do so again after 12 hours, whatever **Keep me signed in** said |
| Upgrade after December 26 | Everyone logs in once more, since the session's cookie has a new name |
| Wrote an MQTT client of your own | It must offer one of the ciphers for HTTPS with TLS 1.2: ECDHE-ECDSA with AES-GCM or ChaCha20-Poly1305. Tracegale's firmware does |

## From 1.0.0-rc.28 to 1.0.0-rc.29

**Firmware**

| If your application | Then |
|---|---|
| Is on a cellular modem, with Zephyr's own driver and PPP | Move to rc.29, and set the options in [Cellular](README.md#cellular). Before it, a device whose logs filled a message of 1 KB between two check-ins got stuck: neither they nor an update came through. If a device in the field doesn't take the update, cut its power. It then checks in at once, with few logs |
| Sets `CONFIG_NET_BUF_TX_COUNT` itself | The build may stop, and says how many it needs: 20 for messages of 1 KB, 22 at most |
| Looks for the detail 22 of a failed connection | While the network isn't up, it's now 114, or 101 on `native_sim` |

**Server:** nothing to change, and the database stays at version 21.

## From 1.0.0-rc.27 to 1.0.0-rc.28

**Firmware:** nothing to change, but one thing to look at:

> [!WARNING]
> **Did you paste credentials into the shell of a device that also logs there?** With rc.3 to rc.27, `tracegale hide` showed them as stars.
> But when a log message came in the middle of a line, the shell printed that line again in full. So a piece of the private key can be in
> that terminal's scroll-back or in a saved log. If others can read those, revoke the device and add it again. From rc.28, `hide`
> shows nothing at all.

| If your application | Then |
|---|---|
| Runs rc.27 on Zephyr v4.5 with a network module that does TCP itself, such as a Wi-Fi chip on a UART | Move to rc.28 soon. When a server hung up without a TLS goodbye, the device could be busy for up to half a second, or 30 seconds with Zephyr's MQTT library |
| Wants to know when a check-in worked, or an update ended | Read [events](README.md#knowing-what-happened) in your loop |
| Has a connection you wrote yourself | Run [`tracegale test link`](README.md#check-your-connection) on a device, once, with a test build. It says if your modem doesn't verify the server |

**Server:** nothing to change, and the database stays at version 21.

## From 1.0.0-rc.26 to 1.0.0-rc.27

**Firmware**

| If your application | Then |
|---|---|
| Uses Tracegale's own thread, or calls `tracegale_check_in()` | Nothing to change. The thread uses about 200 bytes less of its stack |
| Calls `tracegale_run_engine()` from its own loop | A loop that waits for what the call returns, as in [the guide](README.md#running-it-from-your-own-loop), needs no change. Each call now takes one short step, so a check-in takes many calls. Don't take one call for a whole check-in: `tracegale_check_in()` is that |
| Calls `tracegale_run_engine()`, and is short of RAM | The calling thread now needs about 2 KB of stack for Tracegale, not 4. A thread that only connects has the rest: `CONFIG_TRACEGALE_CONNECT_STACK_SIZE`. `CONFIG_TRACEGALE_CONNECT_BLOCKING=y` does without it, and connects inside the call, as before |
| Provides its own connection, with `tg_transport_get()` | Nothing to change. `close()` can now come between two messages: erasing or provisioning a device ends an attempt that's under way, where it used to wait for its end |

**Server:** nothing to change, and the database stays at version 21.

## From 1.0.0-rc.25 to 1.0.0-rc.26

**Firmware:** nothing to change.

**Server:** nothing to change. The database moves to version 21, so going back to rc.25 afterwards needs the backup that the
upgrade takes first. The server now keeps, for 14 days, what each check-in sent and the IP address it came from, about 150 bytes
each. Where an address counts as personal data, set `TRACEGALE_CHECKIN_DETAIL_RETENTION_DAYS` to as few days as you need, from 1.

## From 1.0.0-rc.24 to 1.0.0-rc.25

**Firmware:**

- Delete `CONFIG_TRACEGALE_METRICS_CPU` and `CONFIG_TRACEGALE_METRICS_NET` from your configuration, if you set them: the build
  stops on options that no longer exist. CPU load is reported when the application has `CONFIG_THREAD_RUNTIME_STATS`, and bytes
  sent and received when it has `CONFIG_NET_STATISTICS_USER_API`. To leave them out, leave those off.
- With `CONFIG_TRACEGALE_AUTOSTART=n`, `CONFIG_TRACEGALE_STACK_SIZE` and `CONFIG_TRACEGALE_THREAD_PRIORITY` are no longer
  offered, and Kconfig warns if you set them, which stops a build made with `KCONFIG_WARNING_AS_ERROR`. Delete them: they never
  did anything without the thread.
- Without Tracegale's thread, `tracegale_check_in()`'s timeout used to be ignored. It now limits how long the call waits for a
  check-in already under way in another thread, after which it returns `-TRACEGALE_ERR_TIMEOUT`; with `K_FOREVER` it waits as
  before. Once that one ends, the call makes its own.
- `tracegale_run_engine()` and `tracegale_set_wake_handler()` are new. Nothing else changes for code that uses neither.
- Zephyr v4.1 to v4.3 and the nRF Connect SDK v3.0 and v3.1 are now supported: an application on one of them can take Tracegale
  as it is.

**Server:** nothing to change; the database stays at version 19. A server run from a copy of the repository can now move to
one-click updates: the server guide, "Move to one-click updates". Ticking **Keep me signed in** makes a session last up to 30
days: to cut someone off at once, disable their account, as before. A server installed with an earlier `install.sh` has a
`.env` that everyone on the machine can read: in its server folder, run `chmod 600 .env`.

## From 1.0.0-rc.23 to 1.0.0-rc.24

**Firmware:** nothing to change. `tracegale_mute()` is new, and `struct tracegale_status` has a new last field, `muted_below`.
If you search device logs for the old warnings `Crash not sent yet`, `Metrics not sent`, `Logs not sent` or
`Update not finished yet`, look for `<name> not finished` instead.

**Server:** nothing to change; the database stays at version 19.

## From 1.0.0-rc.22 to 1.0.0-rc.23

**Firmware:**

- **On the nRF91 series:** Tracegale now takes LTE offline for a moment by itself whenever it must change the modem's
  credentials, and brings it back. Devices already provisioned don't notice: nothing changes on them, so nothing is written. If
  your application manages LTE itself and mustn't have it switched under it, define `tracegale_modem_offline()` (see
  [the nRF91 series](README.md#the-nrf91-series)). Enrollment now works there too; it uses security tag 1414987777
  (`CONFIG_TRACEGALE_CLAIM_SEC_TAG`) while a device enrolls, so change that if your application uses it.
- Other chips: nothing to change.

**Server:** nothing to change; the database stays at version 19.

## From 1.0.0-rc.21 to 1.0.0-rc.22

**Firmware:**

- **On the ESP32, ESP32-S2 and ESP32-S3 (Xtensa), rebuild.** Earlier releases faulted at boot on these chips. Crash reports
  are now on by default there, as on Arm and RISC-V, and need a symbol file for each build, as elsewhere. To keep them off,
  set `CONFIG_TRACEGALE_CRASH=n`.
- Other chips: nothing to change.

**Server:** nothing to change; the database stays at version 19. Crashes from Xtensa chips that arrived earlier and weren't
decoded stay that way; new ones decode.

## From 1.0.0-rc.20 to 1.0.0-rc.21

**Firmware:** nothing to change; this release adds the protocol's specification and changes no code.

**Server:** nothing to change; the database stays at version 19.

## From 1.0.0-rc.19 to 1.0.0-rc.20

**Firmware:** nothing to change; this release changes only the server's web view.

**Server:** nothing to change; the database stays at version 19. A device's Logs tab now shows its check-ins between its
records, and the time of day is shown beside "last seen".

## From 1.0.0-rc.18 to 1.0.0-rc.19

**Firmware:** nothing to change. A download now falls back to 1 KB pieces by itself when a larger piece never arrives, as on
some roaming IoT SIMs. If your application or custom transport shrinks Tracegale's image requests itself for that reason,
you can remove that code; leaving it in does no harm.

**Server:** nothing to change; the database stays at version 19.

## From 1.0.0-rc.17 to 1.0.0-rc.18

**Firmware:**

- Over HTTPS, Tracegale no longer uses Zephyr's HTTP client, and no longer turns it on. If your application uses it
  itself, add `CONFIG_HTTP_CLIENT=y` to its own configuration.
- Downloads over HTTPS now keep 4 requests in flight, as they do over MQTT. If a proxy between devices and the server can't
  take pipelined requests, set `CONFIG_TRACEGALE_OTA_WINDOW=1`. nginx, as Tracegale's server ships, takes them.
- Log records waiting on the device are now kept through a restart, in RAM a reset leaves alone. To turn it off, set
  `CONFIG_TRACEGALE_LOGS_KEEP=n`.

**Server:** nothing to change. The database moves to version 19. The MQTT broker now starts after the server and reads a
revocation list the server writes, so its first start after the upgrade waits for the server. A rollout started from the
web view now pauses itself after 5 devices fail its update; change that number on the form, and 0 never pauses it. The API
and the deploy action keep 0 unless you ask.

## From 1.0.0-rc.16 to 1.0.0-rc.17

**Firmware:** nothing to change or check.

**Server:** nothing to change; the database stays at version 18. Operators can now delete symbol files: look on the
**Symbol files** page for builds no device runs any more. If you scrape the server with Prometheus, add an alert on the new
`tracegale_last_backup_timestamp_seconds`, as the server guide's Monitor section shows.

## From 1.0.0-rc.15 to 1.0.0-rc.16

**Firmware:** nothing to change or check.

**Server:** nothing to change; the database stays at version 18. `upgrade.sh` now builds the images one at a time, so the
upgrade itself fits on a 1 GB machine. If you install or upgrade by hand, build the same way:
`docker compose config --services | xargs -r -n 1 docker compose build`. A new setting, `TRACEGALE_NGINX_WORKERS`, can
lower nginx's memory on a large machine; leave it out to keep one worker per CPU thread.

## From 1.0.0-rc.14 to 1.0.0-rc.15

**Firmware:** nothing to change or check.

**Server:** the database moves to version 18, by itself when the server starts. The overview's **Last backup** fills in
with the first backup taken after the upgrade. Every issue there is counts as read for every
account, so the list isn't all bold the first time. Nothing is archived until someone archives it.

## From 1.0.0-rc.13 to 1.0.0-rc.14

**Firmware:** nothing to change or check.

**Server:** signing keys and deploy tokens are listed on a tab of their own, **Updates**, **Keys and tokens**. Their pages and
addresses are unchanged. Server administrators get a **Server** page; on a server built from source it points to
`upgrade.sh`, as before. Nothing else changes, and the database stays at version 16.

## From 1.0.0-rc.12 to 1.0.0-rc.13

**Firmware:** nothing to change or check.

**CI:** to have CI's builds decoded when they crash, add `elf: build/app/zephyr/zephyr.elf` (your build's path) to the deploy step,
or `--elf` to the script. It needs a server on rc.13; an older one refuses the upload with 403 and nothing is deployed.

**Server:**

- **The database moves to version 16.** It records how each release, rollout, symbol file and signing key came in, filled in from
  the audit log for the ones you have. Take a backup first, as `upgrade.sh` does.
- **Updates has tabs**: Rollouts, Releases and Upload a release. The upload form is on its own tab now.
- **Starting a rollout in the web app ends the earlier ones it replaces**, those of the same hardware to the same cohort. Untick
  **End the earlier rollouts** to keep them. The API is unchanged: it still does this only with `replace`.
- Older rollouts a newer one has overtaken show as **Overtaken**. **End the overtaken rollouts** on **Updates** ends them all, and
  changes nothing for the devices.
- The API's releases, rollouts, signing keys and symbol files have `via` (`web`, `api`, `ci`, or empty when unknown); rollouts have
  `overtaken`, and symbol files `uploaded_by`.

## From 1.0.0-rc.11 to 1.0.0-rc.12

**Firmware:** nothing to change or check.

**Server:**

- **A new deploy token needs a device in each of its cohorts.** Give a device its cohort first, on its page under **Settings**, then
  tick the cohort when you make the token. A script that makes tokens through the API gets a 400 for a cohort no device has, with
  `cohorts` listing the ones there are.
- Deploy tokens you already have keep working, and nothing else changes.

## From 1.0.0-rc.10 to 1.0.0-rc.11

**Firmware:** nothing to change or check.

**Server:**

- **API tokens of administrators can do more:** manage projects and members, and for a server administrator also organizations and
  accounts. Revoke any you don't need, on the account page of whoever made them.
- A program that manages customers should use a [service token](../server/README.md#service-tokens) instead.
- Nothing else that used the API has to change. Every call is now in the [API reference](../server/api.md).

## From 1.0.0-rc.9 to 1.0.0-rc.10

Nothing to change or check. Firmware that uses Tracegale works exactly as before, and the server changes only its version number.

**If you wrote your own device code,** look at two things: the protocol document now says to try again after `not_authorized`, waiting
longer each time, and it has [a way to test a whole conversation](../protocol/README.md#check-your-own-device-code).

## From 1.0.0-rc.8 to 1.0.0-rc.9

Nothing to change or check. The documentation is rewritten, and the server's Help with it. The firmware changes only its version
number.

## From 1.0.0-rc.7 to 1.0.0-rc.8

A small release that takes back a setting. If you're on rc.6 or older, go straight to this version, and follow the section below too.

- **If your `prj.conf` sets `CONFIG_TRACEGALE_CRASH_REBOOT_LOG`, remove that line,** or the build fails. Without it, a crash on a board
  whose console is USB still restarts without waiting for the console.
- **The server** changes only its version number.

## From 1.0.0-rc.6 to 1.0.0-rc.7

Nothing has to change in your firmware's code. In this release updates work with encrypted images, and a device's watchdog can no
longer run out at the end of a download.

### Your firmware

- **In a product, add `CONFIG_TRACEGALE_OTA_REQUIRED=y`.** A build whose updates are off then fails instead of warning.
- **If you send encrypted images,** upgrade the server first, then send your devices one more image that isn't encrypted, built
  with this version. Older firmware refuses an encrypted one. Devices need a bootloader that already has your decryption key. See
  [Encrypted images](README.md#encrypted-images).
- **If your build sets `SB_CONFIG_BOOT_ENCRYPTION` already,** updates were off in it, and are now on. Set
  `CONFIG_TRACEGALE_OTA=n` if something else updates the device.
- **If you feed a watchdog between erases in a workaround of your own,** you may be able to drop it: at most 8 pages of 4 KB are
  now erased in a row by default, as during the download.
- **If you corrected the reset cause on an NXP chip** with `tracegale_set_reset_cause()`, you can remove that.
- **If your application replaced `tracegale_update_restart()` only to avoid `LOG_PANIC()`,** you can remove that too.
- **With a custom transport,** `exchange()` can now be called once more after it failed while sending metrics or logs, to ask for an
  update. Connect again if your link makes a connection for each message. If it has one for the whole attempt, return an error
  at once.
- **Over a modem,** look at `CONFIG_TRACEGALE_MAX_MESSAGE` and `CONFIG_TRACEGALE_OTA_WINDOW` in
  [How long an update takes](README.md#how-long-an-update-takes): one team's downloads became three times faster.

### The server

- The database doesn't change. `server/upgrade.sh` still takes its backup first.
- **A crash from calling a null pointer becomes a new issue,** titled "a null pointer called from" its caller, even if the same
  crash had an issue before.

### After upgrading, check

- [ ] The log has no `set-value failure` lines for `tracegale/ota_erased` or `tracegale/ota_head` at start.

## From 1.0.0-rc.5 to 1.0.0-rc.6

Nothing to change in firmware. In this release every page of the web app updates by itself, and you can delete devices.

### The server

- Database version 14. `server/upgrade.sh` migrates it.
- **Revoked devices leave the main device list** and its count, and the overview's. They're under **Revoked**.
  `GET /api/v1/devices` still returns them, with `revoked_at` set.
- **An administrator can delete a revoked device**, on its page or with `DELETE /api/v1/devices/<id>`. One that enrolled stays
  blocked from enrolling again unless the administrator allows it. See "Delete a device" in the server's README.
- **Times in the web app are in each person's own time zone, on a 12-hour clock,** taken from their browser. They were in UTC.
  The API and the server's own logs stay in UTC, so scripts need no change.
- **Every page of the web app updates by itself.** Reload the tabs you have open once after upgrading, to get the new pages.
- **The form that starts a rollout begins at 100%** of the matching devices. It was 10%, so enter less if you go gradually.

### After upgrading, check

- [ ] The foot of each page names your time zone, such as `Asia/Manila (UTC+8)`.
- [ ] The device list shows only devices in use, and **Revoked** has the rest.

## From 1.0.0-rc.4 to 1.0.0-rc.5

Nothing to change in firmware. This release adds deploying from CI.

### New, if you want it

- **Deploying from CI.** Your CI can upload each build and roll it out to a cohort of test devices, with a deploy token and
  the GitHub Actions `actions/deploy` and `actions/status`. See [Deploying from CI](ci.md), which has a workflow to copy and
  a checklist for fitting it to your firmware.

### The server

- Database version 13. `server/upgrade.sh` migrates it.
- **Updates**, **Deploy tokens** is new, for administrators. An account's API tokens are unchanged, and still work for scripts.
- `POST /api/v1/rollouts` takes an optional `"replace": true`. Without it, nothing changes.
- The web app offers the server's certificate authority as `server-ca.pem`, under **Updates**, **From a build machine**.

### After upgrading, check

- [ ] **Updates** links to **Deploy tokens**, and an administrator can make one.

## From 1.0.0-rc.3 to 1.0.0-rc.4

### You may need to change

- **You provision devices by hand through the shell** (the web app's **Add a device** commands). Add
  `CONFIG_TRACEGALE_SHELL_PROVISION=y` to `prj.conf`: `tracegale server`, `cred`, `commit` and `erase` are now off by default,
  because anyone who reaches the shell could change the device's server. Devices already in the field keep their
  credentials; this only matters for provisioning new ones, or for erasing from the shell. Devices that enroll need nothing.
- **Your build has MCUboot with its development key** (no `SB_CONFIG_BOOT_SIGNATURE_KEY_FILE` of your own). Tracegale's
  updates are now off in such a build, and it warns. Set your own key in `sysbuild.conf`. A device already running firmware
  signed with the development key can only be moved to your key by a bootloader that trusts it, which means flashing it
  again; do that before you ship.

### Behaviour that changes by itself

- **Downloads over MQTT are faster:** the device keeps 4 requests in flight. The gain depends on the network stack taking in
  several replies at once: with Zephyr's own TCP, raise its receive window (`CONFIG_NET_TCP_MAX_RECV_WINDOW_SIZE`) to about
  4 KB if RAM allows; with a smaller one, replies wait their turn at the broker, which still works, with less gain.
  `CONFIG_TRACEGALE_OTA_WINDOW=1` goes back to one at a time.
- **`last message` in `tracegale status`** stays the check-in's ID when there was nothing to update.
- **Size:** updates cost about 0.8 KB more flash; the MQTT bindings about 80 bytes more. RAM is unchanged.

### Custom transports

- Optional: add `send()` and `receive()` to `struct tg_transport` (see `transport.h`) to get the faster downloads. Nothing
  breaks without them.

### The server

- No change needed; upgrade it with `server/upgrade.sh` as usual.

### After upgrading, check

- [ ] A device you provision by hand accepts `tracegale cred` (if it says "command not found", the option is missing).
- [ ] The build prints "OTA updates are on for this build". If it says they're off because of the development key, set your key.

## From 1.0.0-rc.2 to 1.0.0-rc.3

Most applications need no change. Check the points that match yours.

### You may need to change

- **Your application reads the reset cause itself** with `hwinfo_get_reset_cause()` and clears it. Tracegale now reads and
  clears it before `main()`, so your code would find 0. Either call `tracegale_reset_cause()` for the bits Tracegale read,
  or set `CONFIG_TRACEGALE_RESET_REASON_CLEAR=n` and pass your reading to `tracegale_set_reset_cause()`.
- **You provide `tracegale_update_restart()` and return without restarting for `TRACEGALE_RESTART_REVERT`.** It used to be
  called once; it's now called again every minute until the device restarts. If your code counts the calls, or treats a
  second call as an error, change it. The guide's example in "Updates and your application" handles both reasons.
- **Your custom transport has buffers of a fixed size.** Nothing changed in `CONFIG_TRACEGALE_MAX_MESSAGE`, but check that
  the buffers follow it: its default is 1,024 bytes with updates on.
- **Your custom transport keeps credentials of its own,** such as in a modem's file system. Add the new optional `erase`
  member of `struct tg_transport`, so `tracegale erase` removes them there too. Until you do, the modem keeps the private
  key after an erase. A transport defined with designated initializers compiles unchanged.
- **Your application uses Tracegale's internal headers** to ask whether the device is provisioned (`tg_store_ready()`). Use
  the public `tracegale_provisioned()` instead, and drop `src/` from your include path.

### Behaviour that changes by itself

Nothing to do, unless you relied on the old behaviour.

- **TLS memory.** Mbed TLS now takes its memory from the C library's heap, as it does without Tracegale. Before, adding
  Tracegale turned on a fixed Mbed TLS heap for the whole application, which on some setups was only 512 bytes and broke
  every connection. If you had set `CONFIG_MBEDTLS_ENABLE_HEAP=n` as a workaround, you can keep it or remove it. A build
  whose Mbed TLS heap is on and under 12,000 bytes now stops, and says what to set.
- **`tracegale commit` is stricter.** It loads the credentials the way TLS will, and refuses ones Mbed TLS can't use, which
  rc.2 accepted and then failed at connect. A device provisioned with good credentials isn't affected.
- **`tracegale_check_in()`** returns `-TRACEGALE_ERR_NOT_PROVISIONED` at once on a device with nothing to connect with,
  rather than after its timeout, and joins an attempt already under way rather than starting a second.
- **Crash reports on Xtensa** (ESP32, ESP32-S2, ESP32-S3) are now off by default, since the server can't decode their
  backtraces. Cortex-M and RISC-V are unchanged.
- **Logs:** `CONFIG_TRACEGALE_LOGS_MESSAGES_PER_CHECK_IN` sets the number of log messages per check-in, 8 as before.
- **The first failure to connect after a start** is logged at info level, not as a warning.

### Over-the-air updates

- **A new image's trial** (`CONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S`) counts from when the application first has its link, on
  a device with `CONFIG_TRACEGALE_LINK_UP_AT_BOOT=n`, instead of from the start. If you set
  `CONFIG_TRACEGALE_OTA_CONFIRM=n` only to stop good images being reverted on such a link, you can turn it back on.
- **Without Tracegale's thread** (`CONFIG_TRACEGALE_AUTOSTART=n`), Tracegale now loads its stored state before `main()`
  (`CONFIG_TRACEGALE_LOAD_AT_BOOT`), so the trial starts at boot. That initializes settings storage before `main()`. If your
  settings backend needs your own code to run first, such as external flash your application powers, set
  `CONFIG_TRACEGALE_LOAD_AT_BOOT=n` and call `tracegale_provisioned()` once it's ready.
- **The second slot is erased as the download goes,** 32 KB at a time, and its end is erased before MCUboot is asked to
  try the image. Set `CONFIG_TRACEGALE_OTA_ERASE_STEP=0` for the old behaviour, all of it first.
- **`tracegale_update_pause(true)`** now waits until a write in progress has finished, which can take as long as one flash
  erase. Don't call it where you can't wait that long, such as with interrupts locked; from an interrupt it returns at once,
  as before.
- **If you also update through MCUmgr,** call `tracegale_update_pause(true)` and then the new `tracegale_update_abandon()`
  before an MCUmgr upload starts.
- **A download interrupted by an upgrade continues.** A device that was partway through a download on rc.2 carries on from
  the same place after it runs rc.3.
- **Settings storage** gains three small values, `tracegale/ota_erased`, `tracegale/ota_head` and `tracegale/ota_wait`, besides
  `tracegale/ota`. Make sure the settings partition has room for a few dozen more bytes.
- **Size:** updates cost about 2 KB more flash and 117 bytes more RAM.

### The server

- Database version 12. `server/upgrade.sh` migrates it.
- A rollout's page shows each device's download progress, for devices on any firmware version.
- Starting a rollout that would reach no device now asks first, in the web app. The API is unchanged.

### After upgrading, check

- [ ] `tracegale status` on one device: it checks in, and names its last error and reset reason.
- [ ] On a device with updates: roll a new version out to it, and watch the progress lines at each tenth of the image and the
  percentage on the rollout's page.
