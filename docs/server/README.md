# Running the Tracegale server

Settings, the API, single sign-on, backups, upgrades and monitoring. To install it step by step, see "Install the server" on the
docs site.

You need Docker with Compose, and nothing else. The first start makes the server's own certificates and secrets.

## What machine it needs
<!-- icon: lucide/hard-drive -->
<!-- summary: Processor, memory and disk for fleets of different sizes. -->

| Fleet | CPU | Memory | Disk |
|---|---|---|---|
| Up to 10,000 devices | 1 core | 1 GB | 20 GB |
| **Up to 100,000 devices: recommended** | **2 cores** | **2 GB** | **200 GB SSD** |
| 100,000 devices that must all be back quickly after an outage | 4 cores | 4 GB | 200 GB SSD |

These were measured, on small machines made with the kernel's own limits and no swap, with Docker and every part of the
server counted: [the report](../reports/2026-12-20-server-sizes.md). Use x86-64: Arm servers, such as a Raspberry Pi, are
untested.

| Machine | What it did |
|---|---|
| **1 core, 1 GB** | Installed, and passed every end-to-end check, decoding real crashes too. 10,000 devices checked in within 30 seconds, 99% answered within 157 ms. A fleet of 100,000 coming back after an outage was all back within 4 minutes, with devices trying again as firmware does |
| **2 cores, 2 GB** | 100,000 devices checking in over 2 minutes were all answered, 99% within 62 ms. After an outage, all 100,000 were back within 2 minutes 11 seconds |
| **4 cores, 4 GB** | After an outage, 90% of 100,000 devices got in at their first try, and all within 1 minute 50 seconds |
| **Memory** | The stack at rest: about 400 to 500 MB with the file cache, of which about 300 MB is its programs' own. Docker alone: under 30 MB |
| **Disk** | 100,000 devices checking in hourly take about 80 GB: their metrics 55 GB for 30 days, their check-ins 25 GB for 90. A backup of that is about 10 GB, by how small real records get, so a week of them on the server is 70 GB, and 30 days are 300 GB. Logs, images and symbol files add to that |

> [!NOTE]
> **The images are built one at a time.** All at once, as `docker compose up` alone does, they need more than 1 GB, and on a
> 1 GB machine without swap the kernel stops Docker itself. `upgrade.sh` and the steps below build them one at a time.

## Start
<!-- icon: lucide/play -->
<!-- summary: Start the stack, create the first account, and choose who can reach each port. -->

One command installs a release on Linux, with finished images, a daily backup and one-click updates:

```sh
curl -fsSL https://jvrpapa05.github.io/tracegale-firmware/install.sh | sudo bash
```

On Windows, in PowerShell opened as administrator:

```powershell
irm https://jvrpapa05.github.io/tracegale-firmware/install.ps1 | iex
```

Both ask one or two questions, and end with the web app's address and a one-time code for the first account.

### From source

For working on the server itself. It builds the images on your machine:

```sh
cd server
docker compose config --services | xargs -r -n 1 docker compose build
TRACEGALE_SERVER_NAMES=fleet.example.com docker compose up -d
docker compose exec server /tracegale setup-code
```

The second line builds the images one at a time. `docker compose up` would build them all at once, which needs more than
1 GB of memory: on a 1 GB machine without swap, the kernel then stops Docker itself.

Then open `https://localhost:8444` and create the first account with that code. It works once, for an hour.

### Names and ports

`TRACEGALE_SERVER_NAMES` lists the names or IP addresses that devices connect to, separated by commas. New devices are told to use
the first. You can change it later: existing devices trust the CA, not this certificate.

| Port | For | Open to |
|---|---|---|
| 8443 | Devices, over HTTPS | The network |
| 8883 | Devices, over MQTT | The network |
| 8444 | Administrators | This machine only |

| To | Do this |
|---|---|
| Reach the admin side from elsewhere | Set `TRACEGALE_ADMIN_BIND`, behind a firewall, a VPN or a [reverse proxy](#behind-a-reverse-proxy-such-as-pangolin) |
| Close the MQTT port | Set `TRACEGALE_MQTT_PORT=127.0.0.1:8883`, or close it in your firewall |

> [!WARNING]
> **Binding to a LAN address?** Docker must start after that address exists, or the port is gone after a reboot. See
> [Admin port gone after a reboot](#admin-port-gone-after-a-reboot).

Browsers warn about the admin page, because its certificate comes from the server's own CA.

## Add devices
<!-- icon: lucide/plus -->
<!-- summary: Enrollment keys and single devices, from the API. -->

In the web app, use **Devices**, then **Enrollment keys** or **Add a device**. The guide "Add devices" shows every step. From the API,
with an [API token](#accounts-and-api-tokens) in `$TOKEN`:

<!-- tabs -->

#### Enrollment key

```sh
curl --insecure -H "Authorization: Bearer $TOKEN" \
  -d '{"name":"line 1","approve":false}' https://localhost:8444/api/v1/enrollment-keys
```

The answer has the key's `id`, its `token` and its `build_file`. The server never stores the token, so this is the only time you see it.

| API | What it does |
|---|---|
| `GET /api/v1/enrollment-keys` | List the keys |
| `POST /api/v1/enrollment-keys/<id>/revoke` | Stop a key at once. Devices it enrolled keep working |
| `DELETE /api/v1/enrollment-keys/<id>` | Delete a revoked key (administrators). Devices it enrolled keep working |
| `POST /api/v1/devices/<id>/approve`, or `/decline` | Decide about a device that waits for approval |

#### One device

```sh
curl --insecure -H "Authorization: Bearer $TOKEN" \
  -d '{"name":"pump 1"}' https://localhost:8444/api/v1/devices
```

The answer has the credentials, `port` for HTTPS and `mqtt_port` for MQTT. The private key appears only this once.

<!-- /tabs -->

A known device that asks again with a new key waits for approval, unless an administrator lets that one device have new keys for eight hours, on its
**Settings** tab: for testing, if a firmware upload erases the device's key. Every enrollment, approval and key change is in the audit
log. The device's side is in `docs/firmware/README.md`.

## Accounts and API tokens
<!-- icon: lucide/users -->
<!-- summary: Who can do what, from the web app, the command line and the API. -->

The guide "Manage members and projects" covers the web app. What else there is:

| Task | How |
|---|---|
| Choose the project in the API | Add `?project=<short name>`, unless the token's account can see only one. A call that needs it and lacks it gets 400, with the account's projects listed |
| Make an API token | Your account page. Or on the server, with full access: `docker compose exec server /tracegale create-api-token <username> <name>` |
| Replace a forgotten password | `docker compose exec server /tracegale reset-password <username>` |
| See which firmware the fleet runs | **Overview**, or `GET /api/v1/fleet/versions` |
| Read the audit log | **Audit log**, or `GET /api/v1/audit` with an administrator's token, filtered by `user` and `action`, paged with `before` |
| Let CI deploy firmware | A [deploy token](#deploy-tokens), which can do nothing else |

### What an API token may do

You choose it when you make the token. It never does more than its account may at the time: to change something, the account has to be an operator or an administrator.

| Area | What's in it | In the API |
|---|---|---|
| Devices | Devices, check-ins, cohorts and enrollment keys | `devices` |
| Crashes | Issues, crashes, coredumps and symbol files | `crashes` |
| Metrics | Metrics, logs, dashboards and alerts | `metrics` |
| Updates | Releases and rollouts | `updates` |
| Settings | Members, projects, signing keys, deploy tokens and the audit log | `settings` |

- **Each area** is nothing, read, or read and write.
- **Projects:** all of yours, or only some. Members, organizations, the audit log and the server's measurements belong to more than one project, so they need a token for all.
- **It ends** after 30 days, 90 days or a year, or when you revoke it.
- **Every token can list its projects,** with `GET /api/v1/projects`.

A call that the token can't make gets 403, and says what's missing:

```json
{"error": "this token has no write access to updates. It has: Read: Devices, Updates. Create another on your account page", "needs": "updates:write"}
```

Tokens made before 1.0.0-rc.40 keep their full access. Your account page shows which they are.

Every call is in the [API reference](api.md).

### Service tokens

For another service, such as a customer portal, that signs up and manages customers by itself. One starts with `tgv_`. A server
administrator makes it under **Organizations**, **Service tokens**. [Sign up a customer](api.md#sign-up-a-customer) has the calls.

| It can | It can't |
|---|---|
| Add, rename and delete organizations and projects | Delete one that still has devices |
| Set an organization's limits | |
| Add members, change their roles and remove them, in every organization | Change or remove a server administrator, or make one |
| | Use any other call: not devices, updates, crashes, metrics or logs |

It expires after the days chosen. What it does is in the audit log under its name.

> [!WARNING]
> It can make an account that can reach a fleet, so guard it like a server administrator's password.

### Limit what an organization may have

A server administrator sets limits under **Organizations**, **Edit**. A customer portal does with a service token, through
[the API](api.md). Without one, there's no limit.

| Limit | What counts | When it's reached |
|---|---|---|
| Devices | All but the revoked ones | Adding one is refused. A device that enrolls is told to ask again in an hour, and gets in once there's room |
| Members | Accounts with a role in it | No more can be added |
| Projects | Every one | No more can be added |
| Storage, in MB | Firmware images and symbol files | Uploads are refused until something is deleted |

Nothing is ever deleted or stopped because of a limit, not even when it's set below what's there. The database itself holds to it, so no way of adding something gets around it.

### Rename or delete an organization or a project

| What | Where |
|---|---|
| A project | Choose its name under **Members**, or under **Organizations** as a server administrator |
| An organization | **Organizations**, **Edit**, as a server administrator |

A project's short name never changes. Deleting asks you to type the name, and can't be undone. One with devices can't be deleted, revoked
ones included, so a mistake can't take a fleet with it. An organization keeps at least one project.

| Limit | Value |
|---|---|
| Passwords | At least 12 characters, and none of the 10,000 most common of that length. Stored with Argon2id |
| Wrong passwords | After 10, at the login or when changing it, the account waits 15 minutes |
| Logins | 10 a minute from each address |
| Sessions | 12 hours, or 30 days with **Keep me signed in** ticked. After single sign-on, always 12 hours |

A request that a role doesn't allow gets 403, and the log says `refused by role`. The last active server administrator can't be
disabled.

<details>
<summary>What happened to accounts from before roles existed?</summary>

They became administrators. Those from before organizations became server administrators, and administrators of the organization
"Default", whose project "default" holds everything that existed.

</details>

## Single sign-on
<!-- icon: lucide/log-in -->
<!-- summary: Sign in through Keycloak, Authentik, Entra ID, Okta, Google or another OpenID Connect provider. -->

People sign in through your organisation's OpenID Connect provider, and their groups there decide their role.

1. At the provider, register Tracegale as a confidential web application, with this redirect URI:

```text
https://<your admin address>/login/oidc/callback
```

2. Have it put the person's groups in the ID token, in a claim named `groups`.
3. Save the client secret in a file that user 65532 can read, such as `oidc-client-secret`, and mount it with a
   `compose.override.yaml`:

```yaml
services:
  server:
    volumes:
      - ./oidc-client-secret:/run/oidc-client-secret:ro
```

4. Set these in `.env`, then run `docker compose up -d`:

| Variable | Meaning |
|---|---|
| `TRACEGALE_OIDC_ISSUER` | The provider's issuer, an `https://` address. Single sign-on is off without it |
| `TRACEGALE_OIDC_CLIENT_ID` | The client ID the provider gave Tracegale |
| `TRACEGALE_OIDC_CLIENT_SECRET_FILE` | The secret's path inside the container, such as `/run/oidc-client-secret`. A file, so the secret isn't in the container's environment |
| `TRACEGALE_OIDC_REDIRECT_URL` | The redirect URI from step 1, exactly |
| `TRACEGALE_OIDC_LABEL` | The provider's name on the login button, such as `Company SSO` |
| `TRACEGALE_OIDC_GROUPS_CLAIM` | The claim that lists groups, `groups` by default |
| `TRACEGALE_OIDC_ADMIN_GROUPS`, `TRACEGALE_OIDC_OPERATOR_GROUPS`, `TRACEGALE_OIDC_VIEWER_GROUPS` | Comma-separated groups that give each role. Someone in several gets the most; someone in none can't sign in |

> [!TIP]
> **It worked if:** the login page has a **Log in with** button. Password logins still work.

| When | What happens |
|---|---|
| **The first sign-on** | Makes an account without a password, named after the person's username or email. It's linked to the provider's unchanging ID for them, never to an email address |
| **Every sign-on** | Sets the role from the groups. An administrator's change lasts until the next one. The last active administrator keeps the role |
| **Someone leaves** | Take them out of the groups. To stop them at once, disable the account too: an open session lasts up to 30 days |
| **The provider is down** | The button says so. The server still starts |

It uses the authorization code flow with PKCE, a state and a nonce, and checks the ID token's signature, issuer, audience and expiry.

## Email
<!-- icon: lucide/mail -->
<!-- summary: A mail server, so that alerts reach people. -->

Alerts go out through an SMTP server of yours. In the web app, open **Server**, then **Set up email**. The password is encrypted with a key that isn't in the
database.

To set it up without the web app, put these in `.env` and run `docker compose up -d`. They go before what's set in the web app, which then only shows them:

| Variable | Default | Meaning |
|---|---|---|
| `TRACEGALE_SMTP_HOST` | None | The SMTP server |
| `TRACEGALE_SMTP_FROM` | | Who the emails are from, such as `Tracegale <alerts@example.com>` |
| `TRACEGALE_SMTP_USER`, `TRACEGALE_SMTP_PASSWORD` | None | The login there |
| `TRACEGALE_SMTP_PORT` | `587` | Its port |
| `TRACEGALE_SMTP_SECURITY` | `starttls`, and `tls` for port 465 | How the connection is encrypted. `none` is only for a relay of your own that asks for no password |
| `TRACEGALE_WEB_URL` | The first of `TRACEGALE_SERVER_NAMES`, and the admin port | Where people open the web app, for the links in emails. Behind a proxy, that's the proxy's address |

The web app takes only the ports that SMTP servers use: 25, 26, 465, 587, 588, 2465, 2525 and 2587. One on another port can be set here.

> [!TIP]
> **It worked if:** **Send a test** on the **Server** page brings you an email. If not, the page says what the SMTP server answered.

The server itself can't reach any other network, since it holds the keys that your devices trust. A container of its own, `outside`, sends the email and has none of
those keys. It also passes sign-ons on to your provider, and copies of the backups to a storage service on the internet. It reaches nothing in your own network
unless you allow it here. It can't read the copies: the backups are encrypted, and the connection to the storage service is the server's own. Its log names each new destination. If you want no copies at all to leave, set `TRACEGALE_BACKUP_STORAGE=none`.

<details>
<summary>My mail server or sign-on provider has a certificate from our own CA</summary>

Give both containers that CA, in a `compose.override.yaml`:

```yaml
x-our-ca: &our-ca
  environment: {SSL_CERT_FILE: /our-ca.pem}
  volumes: ["./our-ca.pem:/our-ca.pem:ro"]
services:
  server: *our-ca
  outside: *our-ca
```

It replaces the public ones, so put those in the file too if you need both.

</details>

## MQTT
<!-- icon: lucide/radio -->
<!-- summary: The broker, and how it keeps devices apart. -->

Devices built for MQTT connect to port 8883, with the same credentials and the same answers. There's nothing to set up, and one fleet can
mix both. [Behind a proxy](#behind-a-reverse-proxy-such-as-pangolin), pass the port through as raw TCP.

The broker is Eclipse Mosquitto, in a container of its own:

| What | How |
|---|---|
| **Identity** | The common name of the device's certificate, whatever the device says. One device can't take over another's connection |
| **Topics** | A device can publish only to `tg/v1/<identity>/up`, and read only `tg/v1/<identity>/down` |
| **Storage** | None: no retained messages or sessions |
| **The server's side** | A Unix socket that only the two share. If the broker is down, the server keeps trying, and HTTPS isn't affected |
| **Revoked devices** | Refused at the handshake. The server writes a revocation list for the broker within about 15 seconds, and pushes the device off if it's connected |
| **A large fleet** | The broker does all its work on one processor thread, and the **Server** page shows how busy that is. A fleet that large does better on HTTPS, which uses them all: [How far one server goes](scale.md) |

## Revoke a device
<!-- icon: lucide/ban -->
<!-- summary: Refuse a device from its next message. -->

Open the device's **Settings** and choose **Revoke device…**, or use `POST /api/v1/devices/<id>/revoke`. It takes effect at the device's
next message, and can't be undone. Over MQTT the broker also refuses its certificate, within about 15 seconds. Revoked devices are
listed under **Revoked**.

> [!WARNING]
> **If a device's key may have leaked,** such as when it was lost or opened up, revoke it. Then add it again as a new device, with new
> credentials. Replacing them remotely is planned for after v1.

## Delete a device
<!-- icon: lucide/trash-2 -->
<!-- summary: Remove a revoked device for good, and what stays behind. -->

An administrator can delete a device once it's revoked, on its page or with the API. One that isn't revoked gets 409.

```sh
curl --insecure -X DELETE -H "Authorization: Bearer $TOKEN" https://localhost:8444/api/v1/devices/<id>
```

| What | When it goes |
|---|---|
| Its record, crashes and update history | At once. Issues keep their counts, and the audit log its events |
| Its logs, metrics and check-ins | When their retention period ends. Nothing shows them meanwhile |
| Backups made before | They still hold it. Restoring one brings the device back, revoked |

**A device that enrolled stays blocked** in the project, with any key. To let it back:

1. Add `?allow_enroll=true` when you delete it. Or later, choose **Allow again** on **Enrollment keys**.
2. Erase its old credentials, with a flash erase, `tracegale erase` or `tracegale_provision_erase()`.

In the API, `GET /api/v1/blocked-serials` lists them, and `DELETE /api/v1/blocked-serials/<id>` allows one again.

> [!WARNING]
> **Was it stolen, with the enrollment token built in?** Revoke that key too. The block goes by the serial a device reports, and
> someone with the token could report another.

## Crashes
<!-- icon: lucide/bug -->
<!-- summary: Symbol files, decoding and the crash API. -->

The server decodes a crash with the firmware's ELF file. Crashes with the same reason and the same first three functions make one issue.

> [!IMPORTANT]
> **Upload the ELF file of every build you ship,** and keep a copy: a build can't be repeated byte for byte. Crashes that arrive first
> wait for it.

From a build machine, with an API token:

```sh
docker compose exec server /tracegale server-ca > server-ca.pem
curl --cacert server-ca.pem -H "Authorization: Bearer $TOKEN" \
  --data-binary @build/zephyr/zephyr.elf "https://localhost:8444/api/v1/symbols?name=zephyr.elf"
```

The server finds the right file by its build ID. The same file again does nothing, and a different one with the same build ID is refused.

| API | What it does |
|---|---|
| `POST /api/v1/symbols?name=<name>` | Upload an ELF file as the body |
| `GET /api/v1/symbols` | List symbol files |
| `DELETE /api/v1/symbols/<build ID>` | Delete one, for a build no device runs any more; decoded crashes keep their backtraces |
| `POST /api/v1/symbols/delete-unused` | Delete those over 30 days old whose build no device runs |
| `GET /api/v1/issues`, `GET /api/v1/issues/<id>` | Issues, and one issue with its crashes |
| `GET /api/v1/crashes`, `?undecoded=true` | Recent crashes, or only those not decoded |
| `GET /api/v1/crashes/<id>`, `.../coredump` | One crash, or its raw coredump |

| Status | Meaning |
|---|---|
| decoding | In progress, or being tried again for the reason in the crash's problem field |
| waiting for symbols | No ELF file with its build ID has been uploaded |
| decoded | It has a backtrace, and belongs to an issue |
| not decoded | It isn't a Zephyr coredump, it has no build ID, or the decoder failed three times |

**What can be decoded:** Arm Cortex-M and RISC-V. On Zephyr v3.7, only the crashing function and its caller on Cortex-M, and only the
crashing function on RISC-V. To look deeper, download the raw coredump, and open it in GDB with Zephyr's
`scripts/coredump/coredump_gdbserver.py`.

> [!WARNING]
> **Coredumps hold device memory,** which can include secrets. Viewers can't download them.

<details>
<summary>How is the decoder kept apart?</summary>

Coredumps come from devices, so they can't be trusted (threat T9). The decoder is a container with no network, a read-only root, almost
no capabilities, its own user, and limits on memory, processes, CPU and time. It can read the symbol files, and nothing else. If it's
down, crashes wait.

</details>

## Updates
<!-- icon: lucide/refresh-cw -->
<!-- summary: Signing keys, releases, rollouts and deploy tokens, and their API. -->

The server stores signed images, and decides which device is offered which. The guide "Update your devices" covers the web app, and
`docs/firmware/README.md` the device's side.

> [!IMPORTANT]
> **The server never signs anything, and never holds a signing key.** Each device's bootloader checks the signature, so a breached
> server can't make a device run firmware you didn't sign.

### Signing keys

Register your key's public half. From then on, an upload must be signed by a registered key. Until then, the server takes any signed
image, and the pages say so. MCUboot's development keys are always refused, because their private halves are public.

Deleting a key marks its releases as not checked. Their running rollouts go on, so end them yourself if the key was stolen.

### Releases

One signed image, for one hardware name. From a build machine:

```sh
curl --cacert server-ca.pem -H "Authorization: Bearer $TOKEN" \
  --data-binary @build/zephyr/zephyr.signed.bin \
  "https://localhost:8444/api/v1/releases?hardware=nrf52840dk/nrf52840&note=Fixes+the+cold+start"
```

| What | Details |
|---|---|
| **Hardware** | Exactly what the devices report, shown on each device's page |
| **Checks** | It reads the version, and checks the hash and signature. A file that isn't a signed MCUboot image, is padded or is already confirmed is refused |
| **Encrypted images** | `zephyr.signed.encrypted.bin` is taken. Only the device can check the contents |
| **The same image again** | Changes nothing |
| **From another computer** | Use the address you open the web app at. `server-ca.pem` is under **Updates**, **Upload a release**, **From a build machine**. Leave out `--cacert` behind a proxy with a public certificate, and let `/api/` past its sign-on |
| **Deleting** | Once all its rollouts have ended. Their history goes too |
| **Storage** | In the database, so backups have them. Recently used ones are kept in memory, up to `TRACEGALE_IMAGE_CACHE_MB` |

### Rollouts

One release, offered to the devices with its hardware: all of them or one cohort, and a percentage of those. Raising the percentage
only adds devices. If two running rollouts match a device, it's offered the one started last.

| A device's status | Meaning |
|---|---|
| offered | It has been offered the image, and hasn't reported the end yet |
| installed | It runs the image, and reached the server with it |
| failed | It failed three times, or can't succeed. It isn't offered this rollout again |

> [!WARNING]
> **Pausing or ending doesn't bring old firmware back,** and devices refuse older versions. To replace a bad release, upload one with a
> higher version. A device that has downloaded the whole image may still install it at its next restart.

### The API

Everything on the Updates pages can be done from a program too: see [Releases and rollouts](api.md#releases-and-rollouts) and
[Signing keys](api.md#signing-keys).

### Deploy tokens

For CI that uploads each build and rolls it out to test devices. One starts with `tgd_`, and belongs to a project, not a person.
[Deploying from CI](../firmware/ci.md) has the GitHub Actions and a workflow to copy. [Uploading from your own tool](../firmware/upload-tool.md) is for an IDE or a script.

| It can | It can't |
|---|---|
| Upload images signed with a registered key | Upload anything while no key is registered |
| Start, change and end rollouts to the cohorts it names | Reach every device, or another cohort |
| Delete releases it uploaded itself | Delete anyone else's |
| Read releases and rollouts | Use any other route: that gets 403 |

It expires after the days chosen. Once expired or revoked, it gets 401. It takes no `?project=`, since it works only in its own. What
it does is in the audit log under its name, and its uploads show it as **Uploaded by**.

## Metrics
<!-- icon: lucide/chart-line -->
<!-- summary: The metrics API, and how much space reports take. -->

The guide "Watch your fleet's metrics" explains the charts, and `docs/firmware/README.md` what devices report.

| API | What it does |
|---|---|
| `GET /api/v1/metrics` | Every metric name the fleet has reported, with its kind, `gauge` or `counter` |
| `GET /api/v1/metrics/<kind>/<name>?range=` | The fleet's figures for each hour and firmware version: count, sum, lowest and highest. `range` is `24h` (the default), `7d`, `30d`, `90d` or `1y` |
| `GET /api/v1/devices/<id>/metrics?range=` | The names a device reported in the period. `range` is `24h`, `7d` or `30d` |
| `GET /api/v1/devices/<id>/metrics/<kind>/<name>?range=` | A device's reports of one metric, each with its time, value, period and firmware version |

The firmware's own metrics start with `sys.`, such as `sys.heap_free`, so they never mix with an application's.

| What | Details |
|---|---|
| **Storage** | A report with nine values takes about 760 bytes. 100,000 devices checking in hourly need about 1.8 GB a day, or 55 GB for 30 days |
| **Retention** | Reports for `TRACEGALE_METRICS_RETENTION_DAYS`, and the fleet's hourly figures for `TRACEGALE_METRICS_FLEET_RETENTION_DAYS`. Whole days go at once |
| **Names** | At most `TRACEGALE_METRICS_MAX_NAMES`. Values of any more are dropped, and the log says `metric values dropped` |
| **Rate** | Each device has a limit for reports, apart from check-ins |

## Logs
<!-- icon: lucide/scroll-text -->
<!-- summary: Searching records with the API, and how long they're kept. -->

Devices with `CONFIG_LOG=y` send what they logged. The guide "Read your devices' logs" explains the page. In the API,
`GET /api/v1/logs` gives records, newest first:

| Parameter | Values |
|---|---|
| `q` | Text the message contains, ignoring case |
| `level` | `error`, `warning`, `info` (the default) or `debug`: that level and the more severe ones |
| `device` | A device ID |
| `range` | `1h`, `24h` (the default), `7d` or `14d` |
| `limit` | 1 to 500, 100 by default |
| `before` | The `next` of the reply before, for the page after it |

<details>
<summary>What's in a record?</summary>

| Field | Meaning |
|---|---|
| `at` | When it was logged, worked out from the device's uptime. If `at_known` is false, the device couldn't say, and this is when it arrived |
| `boot`, `seq` | The device's start, and the record's number in it |
| Level | From 1, error, to 4, debug |

It also has the device, when it arrived, the module, the message, the firmware version, and the ID of the message that brought it.

</details>

| What | Details |
|---|---|
| **Retention** | `TRACEGALE_LOGS_RETENTION_DAYS`. Whole days go at once |
| **Daily limit** | `TRACEGALE_LOGS_MAX_PER_DEVICE_DAY` for each device. The rest are dropped, and the log says `log records over the device's daily limit were dropped`. The count starts again each day, in UTC, and when the server restarts |

## Settings
<!-- icon: lucide/settings -->
<!-- summary: Every variable, its default, and what it does. -->

Put them in `server/.env`, then run `docker compose up -d`.

### Names and ports

| Variable | Default | Meaning |
|---|---|---|
| `TRACEGALE_SERVER_NAMES` | `localhost` | Names devices connect to |
| `TRACEGALE_DEVICE_PORT` | `8443` | Port for devices, over HTTPS |
| `TRACEGALE_MQTT_PORT` | `8883` | Port for devices, over MQTT. Docker's port syntax, so `127.0.0.1:8883` keeps it on this machine. The web app shows it in provisioning commands and enrollment build files, so behind a proxy that uses another port, set the port devices reach |
| `TRACEGALE_ADMIN_PORT` | `8444` | Port for administrators |
| `TRACEGALE_ADMIN_BIND` | `127.0.0.1` | Address the admin port listens on |
| `TRACEGALE_NGINX_WORKERS` | `auto`, one per CPU thread | How many nginx processes answer devices and administrators, each about 7 MB. `auto` counts every thread of the machine, even when Docker limits the server's CPUs, so on a large machine shared with other work, `2` saves memory. Fewer workers slow how fast a large fleet reconnects after an outage |
| `TRACEGALE_TRUSTED_PROXY` | `127.0.0.1/32`, which trusts nothing | The one reverse proxy, as an address or range, whose `X-Forwarded-For` gives an administrator's real address. See [Behind a reverse proxy](#behind-a-reverse-proxy-such-as-pangolin) |

### How long data is kept

| Variable | Default | Meaning |
|---|---|---|
| `TRACEGALE_EVENT_RETENTION_DAYS` | `90` | How long check-in records, the count of each hour's, and what alerts found are kept. Whole days go at once |
| `TRACEGALE_CHECKIN_DETAIL_RETENTION_DAYS` | `14` | How long each check-in's details are kept for its panel: what the device sent, whether over HTTPS or MQTT, and over HTTPS the IP address it came from. About 150 bytes each. From 1 to 3660, and never longer than the check-ins. Whole days go at once |
| `TRACEGALE_CRASH_RETENTION_DAYS` | `90` | How long crashes and their coredumps are kept. Issues keep their counts |
| `TRACEGALE_METRICS_RETENTION_DAYS` | `30` | How long each device's reports of metrics are kept, from 1 to 3660. Whole days go at once |
| `TRACEGALE_METRICS_FLEET_RETENTION_DAYS` | `400` | How long the fleet's hourly figures are kept, from 1 to 3660 |
| `TRACEGALE_LOGS_RETENTION_DAYS` | `14` | How long devices' log records are kept, from 1 to 3660. Whole days go at once |
| `TRACEGALE_AUDIT_RETENTION_DAYS` | `400` | How long the audit log keeps events, from 30 to 3660 |

### Sizes and limits

| Variable | Default | Meaning |
|---|---|---|
| `TRACEGALE_METRICS_MAX_NAMES` | `1000` | How many different metric names the fleet may have, from 20 to 100,000. Values of names beyond it are dropped |
| `TRACEGALE_LOGS_MAX_PER_DEVICE_DAY` | `10000` | Log records each device may store a day, from 100 to 10,000,000 |
| `TRACEGALE_CRASHES_MAX_PER_DEVICE_DAY` | `50` | Crashes each device may upload a day, from 1 to 10,000. The device keeps the next one, and sends it later |
| `TRACEGALE_ENROLL_MAX_PER_KEY_DAY` | `10000` | New devices each enrollment key may add a day, from 1 to 1,000,000. Raise it before a larger production run |
| `TRACEGALE_SYMBOL_MAX_MB` | `256` | Largest ELF file accepted |
| `TRACEGALE_IMAGE_MAX_MB` | `16` | Largest firmware image accepted, from 1 to 1024 |
| `TRACEGALE_IMAGE_QUOTA_MB` | `2048` | Most space all of a project's firmware images may take together, in the database. An upload past it is refused; delete old releases |
| `TRACEGALE_IMAGE_CACHE_MB` | `256` | Memory for firmware images that devices are downloading. At least `TRACEGALE_IMAGE_MAX_MB` |
| `TRACEGALE_LOG_LEVEL` | `info` | What the server's own log says. The same line comes at most 20 times in 10 seconds, and then `left_out` says how many more there were. `debug` leaves nothing out, and adds a line for every check-in, report of metrics and batch of logs, which is about 850 bytes a check-in |

Of each part's own log, which `docker compose logs` shows, the newest 100 MB are kept. To send them elsewhere, give the services another `logging` in a
`compose.override.yaml`.

### Backups

| Variable | Default | Meaning |
|---|---|---|
| `TRACEGALE_BACKUP_RECIPIENT` | None, so `backup.sh` refuses | The age public key (`age1...`) backups are encrypted to. See [Back up](#back-up) |
| `TRACEGALE_BACKUP_STORAGE` | None | Allows copies of the backups to an S3 storage in your own network, such as `http://192.168.1.20:9000`, or on another port than 443. A service on the internet needs nothing here. With `none`, no copy can leave this machine, whatever is set in the web app |

[Single sign-on](#single-sign-on) and [email](#email) have sections of their own.

## Behind a reverse proxy, such as Pangolin
<!-- icon: lucide/globe -->
<!-- summary: Let devices and people in from outside your network. -->

| Ports | Proxy them as | Why |
|---|---|---|
| Devices, `TRACEGALE_DEVICE_PORT` and `TRACEGALE_MQTT_PORT` | **Raw TCP, passed straight through** | Devices prove who they are with their own certificate during TLS. A proxy that ended TLS would hide it, and every device would be refused |
| Admin, `TRACEGALE_ADMIN_PORT` | Normal HTTPS | Tracegale's certificate comes from its own CA, so the proxy must skip verifying it, or trust that CA |

1. List the public name first in `TRACEGALE_SERVER_NAMES`, because devices check it.
2. Set `TRACEGALE_ADMIN_BIND` to the LAN address that the proxy reaches. Docker must then
   [start after that address exists](#admin-port-gone-after-a-reboot).
3. Set `TRACEGALE_TRUSTED_PROXY` to the proxy's address. Without it, all administrators share one login limit.
4. If the proxy has its own sign-on, let `/api/` through, so that build machines can upload with their tokens.
5. Allow large uploads at `/symbols`, `/releases` and their API routes, and check the proxy's timeout. Pangolin's is 30 minutes.

<details>
<summary>Can a device port share a public port with other services?</summary>

Yes, if the proxy chooses by the name sent at the start of TLS (SNI), and still passes the connection through untouched. Traefik calls
this a TCP router with `HostSNI`. Give devices the public name, not an address.

</details>

## Upgrade
<!-- icon: lucide/circle-arrow-up -->
<!-- summary: Move to a new version, with a backup first, and how to go back. -->

```sh
./upgrade.sh <version> /var/backups/tracegale
```

The version is a tag, commit or branch. The script takes a [backup](#back-up) into that folder, moves the checkout, rebuilds, waits
until everything is healthy, and restarts nginx. If the new version doesn't start, it says how to go back. `--no-backup` in place of the
folder skips the backup.

> [!TIP]
> **It worked if:** the foot of every page shows the new version, such as "Tracegale 1.0.0 (build c1a79f5)". `/tracegale version` and the
> metric `tracegale_build_info` say it too.

You can go from any version to any later one in one step. The database migrates itself, and every migration is tested on a real database
from the version before.

> [!CAUTION]
> **Never run `docker compose down -v` on a real install.** It deletes the database and the CA keys. Without a backup, every device would
> have to be provisioned again.

### With one click

A server installed from a release's bundle updates from its **Server** page: **Check now**, then **Update now**. It takes a backup
first, shows each step, and goes back to the old version by itself if the new one doesn't start. Only server administrators see the
page, and every update is in the audit log.

To install from a bundle, take it out of the release's image and run `install.sh` in its folder:

```sh
mkdir tracegale && cd tracegale
id=$(docker create ghcr.io/jvrpapa05/tracegale-release:<version>)
docker cp "$id":/release - | tar -x && docker rm "$id"
tar -xzf release/bundle.tar.gz && rm -r release
./install.sh <name devices connect to> /var/backups/tracegale
```

You don't have to be root, only allowed to use Docker. Then name a folder of your own for the backups.

<details>
<summary>What if the registry asks for a login?</summary>

Log in for yourself, then for the updater, which runs apart from you. In the server's folder:

```sh
docker login <registry>
docker --config .docker login <registry>
```

</details>

<details>
<summary>How do I stop it from looking for updates every day?</summary>

Set `TRACEGALE_UPDATE_CHECK=off` in `.env` and run `docker compose up -d updater`. **Check now** still works.

</details>

### Move to one-click updates

A server started from a copy of the repository moves to a bundle install with its data and settings. Unpack the bundle of the
version it runs, or a newer one, into an empty folder as above, then, in place of `install.sh`'s usual arguments:

```sh
./install.sh --move /path/to/the/copy/server /var/backups/tracegale
```

It checks that the release can run on this database, fetches its images while the old server runs, takes a backup, copies the
old server's `.env`, and starts the release in its place, on the same data. The server is down only while its containers restart.
If the release doesn't start, the old server starts again.

> [!WARNING]
> **Afterwards, never run `docker compose` in the old folder.** It's the same Compose project, so `up` would bring back the old
> version and `down -v` would delete the server's data. Point anything that used it, such as a backup job, at the new folder, and
> delete the old one once you've checked the server.

<details>
<summary>How do I go back to an older version?</summary>

Restore the backup from before the upgrade, with the old version, onto a new install. The server refuses a database newer than itself.

</details>

<details>
<summary>How do I upgrade by hand?</summary>

The same, without the backup:

```sh
git pull
export TRACEGALE_COMMIT=$(git rev-parse HEAD)
docker compose config --services | xargs -r -n 1 docker compose build
docker compose up -d --wait
docker compose restart nginx
```

nginx reads `deploy/nginx.conf` only when it starts.

</details>

## Back up
<!-- icon: lucide/archive -->
<!-- summary: Encrypted backups of the whole server, while it runs. -->

A backup has the database, the CA keys and other secrets, and the symbol files. Restored on a new host, devices reconnect with the
credentials they already have.

### Once: make a key

1. Make the key pair, on a machine that isn't the server:

<!-- tabs -->

#### With age

[age](https://age-encryption.org) is a standard encryption tool.

```sh
age-keygen -o tracegale-backup.key
```

#### Without age

On the server. Move the file off it at once.

```sh
docker compose run --rm backup backup-key > tracegale-backup.key
```

<!-- /tabs -->

2. Put the public key it prints in `.env`, as `TRACEGALE_BACKUP_RECIPIENT`. It's one line of about 2,000 characters that starts with
   `age1pq1`, or a short one that starts with `age1`, from an age older than 1.4.
3. Keep `tracegale-backup.key` away from the server, such as in a password manager and on paper.

> [!CAUTION]
> **Without that file, no backup can be restored.** Anyone who has it and a backup has your device CA's key. The server holds only the
> public key, so someone who takes it over can't read old backups.

### Each backup

A server installed from a release makes them itself, every night, and copies them to a storage service if you like. The web app has it under **Server**,
**Backups**: [Back up, and keep a copy elsewhere](../../server/internal/admin/help/15-backups.md).

By hand, or for a server built from source:

```sh
./backup.sh /var/backups/tracegale
```

It writes a new file there, with a copy of `.env` beside it. Then it removes what's no longer needed: of the last two days all stay, before that the last of
each day, for 30 days, and the newest seven always. For another number of days, name it last: `./backup.sh /var/backups/tracegale 90`. Built from source,
have cron run it every day:

```text
15 3 * * * /opt/tracegale/server/backup.sh /var/backups/tracegale
```

- [ ] Keep a copy of each file off the host
- [ ] Back up right after adding many devices, such as a production run. A restore refuses the ones it doesn't know, until you take them back

<details>
<summary>What's inside a backup?</summary>

A tar file. `MANIFEST.json` says when it was made, by which version of Tracegale, and the database's version. The two `.age` parts are the database (`pg_dump`'s custom
format) and the volumes, encrypted as they're produced, so nothing plain reaches a disk. The age tool opens them too:

```sh
age -d -i tracegale-backup.key database.dump.age > database.dump
```

</details>

## Restore
<!-- icon: lucide/archive-restore -->
<!-- summary: Bring a server back on a new host, and have its devices carry on. -->

1. On the new host, check out the same version or a later one, or unpack the bundle of its release. Don't start it. Without a `.env` there, `restore.sh` takes the
   one that was kept beside the backup.
2. If the host has another name, set `TRACEGALE_SERVER_NAMES`. Point the old name at the new host too, because devices still use it.
3. Restore:

```sh
./restore.sh tracegale-20261115T031500Z.tgbackup tracegale-backup.key
```

It brings back the keys, the symbol files and the database, then starts everything. A backup from an older version is upgraded, and one
from a newer version is refused. Everyone has to log in again.

### What was done after the backup

It's lost with the old server. `restore.sh` says so at its end, and holds back what could do harm:

| Since the backup | After the restore | What to do |
|---|---|---|
| Devices or enrollment keys were added | They're refused. They show under **Server**, **Unknown devices**, as they ask, which can take an hour | Take them back there, but not one that you had revoked since |
| Rollouts were ended | All rollouts are paused | Under **Updates**, end those again, and resume the rest |
| Devices, keys, tokens or accounts were revoked | They work again | Revoke them again |
| Names, cohorts, roles or passwords were changed | The old ones are back | Change them again. A cohort decides which updates a device gets, so look at those before you resume a rollout |
| Accounts, projects, releases or symbol files were added | They're missing | Add them again, or run your CI again |
| Crashes, logs and metrics arrived | They're missing | Nothing. Devices send the next ones as always |

<details>
<summary>It stopped part way, or refuses to run?</summary>

It refuses an install that has already run, so that it can never replace a working CA. If a restore stopped part way, run
`docker compose down -v` **on the new host only**, and start again.

</details>

<details>
<summary>I brought back a snapshot of the whole machine instead</summary>

The same is lost, and the server doesn't know it. Tell it, with the time of the snapshot, and it pauses the rollouts and ends all sessions:

```sh
docker compose exec server /tracegale after-restore 2026-12-17T03:15:00Z
```

</details>

`server/test/restore_drill.py` runs all of this, with a real device, in the project's full checks.

## Monitor
<!-- icon: lucide/activity -->
<!-- summary: Prometheus measurements, and the alerts worth having. -->

The server's own measurements are at `/api/v1/server/metrics` on the admin port, in Prometheus' text format. They need an API token of a
server administrator, with **Metrics** at **Read** and for all projects:

```yaml
scrape_configs:
  - job_name: tracegale
    scheme: https
    metrics_path: /api/v1/server/metrics
    authorization:
      credentials_file: /etc/prometheus/tracegale-token   # a server administrator's API token
    tls_config:
      ca_file: /etc/prometheus/tracegale-ca.pem           # from: docker compose exec server /tracegale server-ca
    static_configs:
      - targets: ["tracegale.example.com:8444"]
```

| Measurement | What it says |
|---|---|
| `tracegale_device_messages_total{type, result}` | Every device message answered, over HTTPS and MQTT, by type (`hello`, `metrics`, `logs`, `img_get`, ...) and result (`ok`, `server_busy`, `rate_limited`, `not_authorized`, ...) |
| `tracegale_device_message_seconds_total{type, result}` | Time spent answering them; divided by the count, the average |
| `tracegale_device_requests_in_flight`, `..._limit` | Messages being answered now, and the most at once |
| `tracegale_devices{state}` | Active, online and revoked devices, in every organization |
| `tracegale_db_connections{state}`, `tracegale_db_connection_waits_total` | The database pool, and how often the server waited for a connection |
| `tracegale_database_bytes`, `tracegale_table_bytes{table}`, `tracegale_symbol_files_bytes` | Storage, by table |
| `tracegale_disk_free_bytes` | Free space on the disk with the symbol files, usually the database's too |
| `tracegale_retention_last_success_timestamp_seconds{step}`, `tracegale_retention_failures_total{step}` | Each hourly clean-up |
| `tracegale_mqtt_bridge_connected` | 1 while the server is connected to the MQTT broker |
| `tracegale_mqtt_broker_busy_ratio` | How much of its time the broker's one thread has something to do, from 0 to 1 |
| `tracegale_last_backup_timestamp_seconds` | When the backup tool last finished a backup; missing until the first |
| `tracegale_last_backup_copy_timestamp_seconds` | When a backup was last copied to a storage service; missing until the first |

### Alerts worth having

- [ ] `server_busy` or `rate_limited` results grow
- [ ] Messages in flight come near the limit
- [ ] Connection waits grow
- [ ] Free disk is under 10%
- [ ] The last backup is over a day old: `time() - tracegale_last_backup_timestamp_seconds > 93600`
- [ ] The last copy elsewhere is as old: `time() - tracegale_last_backup_copy_timestamp_seconds > 93600`
- [ ] A retention step hasn't succeeded for a day
- [ ] The MQTT bridge is at 0 for more than a few minutes
- [ ] The MQTT broker is over 0.9 busy for more than an hour. A fleet that large does better on HTTPS
- [ ] From outside, the device port doesn't answer

The **Server** page has an **Inbox** for server administrators: settings to change (a name only this machine has, no backups, a proxy setting
that trusts too much), a disk nearly full, a late backup, an email that didn't go, unknown devices or a new version. Each says what to do, and goes
away once it's put right. The **Overview** lists them too, and the log says the settings at each start.

**Without Prometheus,** say on the **Server** page who gets an [email](#email) when this server needs someone. Server administrators also see the essentials there: disk, memory, CPU, the MQTT broker, the messages being
answered, the last backup, the database's size, and devices online in every project. What needs someone is also under **Needs
you** on the **Overview**: a disk 80% full, or the percentage chosen there, first in the list from 90% or under 2 GB free; a backup two hours late, first
once a second one is missing or when there's none; a copy of the backups that failed; memory or CPU over 85%; the MQTT broker from 90%.

## On a bad day
<!-- icon: lucide/cloud-lightning -->
<!-- summary: What happens when the machine loses power, a part dies or the disk fills up. -->

Nothing here needs you, but for the room on the disk. A device forgets a record only once the server says that it's stored, and the server says so only once it
is on the disk.

| When | What happens |
|---|---|
| **The machine loses power** | Docker starts every part again when the machine is back. Devices try again by themselves |
| **One part dies** | Docker starts it again. Devices that were waiting on it try again |
| **The disk is full** | Devices are told to come back later, and keep what they have. Pages say that the database isn't answering. Make room, and it goes on by itself within a minute |
| **The clock is wrong** | Once it's right again, every device is answered within half a minute. While it's more than a week off, nothing is deleted for its age for a day, and the overview says so |
| **The whole fleet comes at once** | When there are too many, devices are told to come back in half a minute, and an update goes on where it was. Devices that keep crashing take turns with the update that mends them. [What one server takes](scale.md) |
| **The disk returns wrong data** | The next backup fails, and the overview says that one is missing. Restore the last good one on another disk |

The first four are tested before every release, with devices checking in all the while: every message that had been acknowledged is there afterwards, once.
Reports: [the first three](../reports/2026-12-25-bad-days.md), [the database's return](../reports/2027-01-02-database-comes-back.md),
[the clock and the restore](../reports/2026-12-26-restores-and-clocks.md), and
[the whole fleet](../reports/2026-12-26-a-fleet-updates.md).

> [!NOTE]
> **Was your server installed before 1.0.0-rc.31?** Then turn on the checksums that notice a failing disk, once. The server is away meanwhile: seconds for a small
> database, minutes for a large one.
>
> ```sh
> docker compose stop server db
> docker compose run --rm --no-deps --entrypoint pg_checksums db --enable --pgdata /var/lib/postgresql/data
> docker compose up -d
> ```

## Debug
<!-- icon: lucide/wrench -->
<!-- summary: Logs, message IDs, and an admin port that's gone after a reboot. -->

```sh
docker compose ps
docker compose logs server
```

Logs are JSON. Each device message has its device and its message ID, the same one that `tracegale status` shows on the device.

### Admin port gone after a reboot

**You see:** every container is healthy, but nothing answers on 8443 or 8444, and nginx has no networks:

```sh
docker inspect tracegale-nginx-1 --format '{{json .NetworkSettings.Networks}} {{json .NetworkSettings.Ports}}'
# {} {}    when it has gone wrong
```

**Fix it:** recreate nginx. A restart doesn't help.

```sh
docker compose up -d --force-recreate --no-deps nginx
```

**Prevent it:** make Docker start after the address exists. On systemd-networkd hosts, limit the wait to the interface that carries the
address:

```ini
# /etc/systemd/system/systemd-networkd-wait-online.service.d/override.conf
[Service]
ExecStart=
ExecStart=/usr/lib/systemd/systemd-networkd-wait-online --interface=eth0 --ipv4 --timeout=30
```

```sh
systemctl daemon-reload
systemctl enable systemd-networkd-wait-online.service
```

With NetworkManager, enable `NetworkManager-wait-online.service` instead.

<details>
<summary>Why does it happen?</summary>

`TRACEGALE_ADMIN_BIND` is a LAN address that the host gets from DHCP, and Docker restored the containers before it arrived. nginx couldn't
bind it, and Docker left it running with no network. nginx's health check tests only its configuration, so it passes.

A DHCP reservation or a static address arrives sooner. Binding `0.0.0.0` avoids it, but opens the admin port on every interface.

</details>

## What each part can see
<!-- icon: lucide/shield-check -->
<!-- summary: Each container, what it can reach, and which secrets it can read. -->

| Service | Can reach | Secrets it can read |
|---|---|---|
| `nginx` | The network and the Unix sockets | The server certificate's key |
| `broker` | The network and its own socket. Not the database's network | The server certificate's key |
| `server` | The database, its own sockets, and those of the decoder, the broker and `outside` | Device CA key, session key, database password |
| `outside` | Your mail server, your sign-on provider, and storage services on the internet, over HTTPS. It's alone on its network, and only the server reaches its socket | The mail server's password |
| `decoder` | Nothing: it has no network. Only the server reaches its socket. GDB runs as a user of its own for each worker, which can write nowhere | None. It reads symbol files, and can't write them |
| `db` | Nothing outside. It runs as PostgreSQL's own user, never root | Database password |
| `init` | Nothing at all. It runs once at startup | All of them, because it creates them. It's the only one with the server CA's key |
| `updater` | Docker, to install releases and to run `backup`. It has no network, and only the server reaches its socket. The server can ask it for an update that's signed, for a backup, and for the encrypted backups, and for nothing else | The settings in `.env` |
| `backup` | The database. It runs only when the updater, `backup.sh` or `restore.sh` starts it | All of them, to back them up and restore them. It encrypts them before they leave it, and holds no key that decrypts |

`server` and `db` have no route to the internet. Containers run read-only with no capabilities, except `db`, which needs to write,
`init`, which sets file owners, and `decoder`, which may change users and nothing else.
