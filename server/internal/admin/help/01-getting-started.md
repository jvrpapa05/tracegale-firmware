# Getting started
<!-- order: 1 -->
<!-- icon: lucide/compass -->
<!-- summary: Create the first account, log in, and find your way around. -->

## Create the first account

1. On the server, in Tracegale's `server` folder, get a one-time setup code:

```sh
docker compose exec server /tracegale setup-code
```

2. Open Tracegale in a browser. You'll see **Create the first administrator**.
3. Enter the code, choose a username and a password of at least 12 characters, and choose **Create account**.

![The setup page. The setup code goes in the outlined box.](images/setup.png)

> The code works once, for an hour. Run the command again for a new one. The setup page closes for good once an account exists.

## Find your way around

The **Overview** shows what needs you, and how the fleet's last day went.

![The Overview. What needs you is in the outlined list.](images/overview.png)

Each device has a line for the last 24 hours, or for the 7 or 30 days you choose:

| On the line | Means |
|---|---|
| A tick | The device checked in |
| An orange dot | It crashed |
| A dark pill | It installed an update, to the version on it. An outlined pill is still downloading, and an orange one failed |
| A ring, then dots | It was last heard from there, and has been silent since |

With more than 20 devices, a line stands for all the devices on one firmware version, and those in trouble have lines of their own
below. Point at a line to see the time; choose it to open the device.

**Drag** a line to see earlier times, and **scroll** on it to zoom, as on a map. On a phone, use one finger and two.

The menu is in groups, which you can fold. It stays as you leave it.

| Group | Page | What it's for |
|---|---|---|
| | **Overview** | What needs you, and the fleet's day |
| | **Dashboards** | Your own pages of charts and numbers |
| **Fleet** | **Devices** | Which devices are online, and everything about each one |
| | **Enrollment** | Let devices add themselves |
| **Health** | **Issues** | Crashes grouped by cause, with backtraces |
| | **Alerts** | Who gets an email, and when |
| | **Logs** and **Metrics** | What devices logged and measured |
| **Firmware** | **Updates** | Send signed firmware, a few devices at a time |
| | **Symbols** | Each build's ELF file, which decodes its crashes |
| **Administration** | **Members** and **Audit log** | For administrators: who can log in, and who did what |
| | **Organizations** and **Server** | For server administrators: customers, and the server's own disk, email and updates |

**Get started** connects your first device, with commands to copy.

For server administrators, **Needs you** also lists what the server itself needs, such as a disk nearly full or no backup in two days. It opens with what to do, and the **Inbox** tab of the **Server** page has all of it.

### Everything about one row

A log record, a check-in, a crash or an audit event opens beside its list, which stays where it was. Devices, rollouts and releases open their own page as before; the button at the end of their row shows the details beside the list.

| To | Do this |
|---|---|
| See or copy exactly what a device sent, in a check-in, a metric report or a log record | **JSON**, at the bottom |
| Get an address to send to someone | **Open as a page** |
| Go back to the list | **Close**, or press `Esc` |

### Keep the server up to date

**Administration**, **Server** shows the version this server runs. How it updates depends on how it was installed:

| Installed | To update |
|---|---|
| From a copy of the source | `./upgrade.sh <version> <backup folder>` on the server, as the page says. It backs up first. To update with one click instead, move it to a bundle install once with `./install.sh --move`: the server guide, "Move to one-click updates" |
| From a release bundle | **Check now**, then **Update now**. It backs up first, shows how far it is, and goes back by itself if the new version doesn't start. The page behind it can't be used meanwhile |

Only server administrators see this page, and every update is in the audit log.

> [!TIP]
> Press `/` to jump to the search box, which finds a device by name or ID. Your name, at the foot of the sidebar, opens your account, API tokens, the light or dark theme, and **Log out**.

Next: [Add devices](02-add-device.md).
