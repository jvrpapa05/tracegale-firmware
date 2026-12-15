# Getting started

<!-- order: 1 -->
<!-- summary: Create the first account, log in, and find your way around. -->

Tracegale collects crash reports from your Zephyr devices, turns each crash into a backtrace, and groups crashes with the same cause
into issues. It runs on your own server with Docker Compose.

## Create the first account

The first time you open Tracegale, it asks you to set it up. The setup page needs a one-time code, which proves you run the server.

1. On the server, in Tracegale's `server` folder, run this to get a code:

```
docker compose exec server /tracegale setup-code
```

2. Open Tracegale in a browser. You'll see **Set up Tracegale**.
3. Enter the code, then choose a username and a password of at least 12 characters, and choose **Create account**.

![The setup page. The setup code goes in the outlined box.](images/setup.png)

> The code works once, for an hour. Run the command again for a new one. Once an account exists, the setup page closes for good.

## Find your way around

After you log in, the **Overview** shows your fleet's vital signs at a glance: how many devices are online, the share that didn't
crash, how many crashes came in, and whether any are waiting to be decoded, then charts by day of devices, logs and crashes. Each
number opens the list behind it, and the pills at the top right choose the period.

![The Overview. The numbers across the top summarise the last 14 days.](images/overview.png)

The sidebar on the left lists the sections, in two groups. On a phone, the menu button at the top left opens it.

| Section | What it's for |
|---|---|
| **Overview** | The fleet's health at a glance |
| **Devices** | See which devices are online, and open one for its details, crashes, logs, metrics and updates |
| **Issues** | Crashes grouped by cause, with backtraces |
| **Logs** and **Metrics** | What devices logged and measured |
| **Updates** | Send signed firmware to devices, a few at a time |
| **Symbol files** | Each firmware build's ELF file, which Tracegale needs to decode that build's crashes |
| **Enrollment keys** | Let devices add themselves on first boot |
| **Members** and **Audit log** | For administrators: who can log in, and every change anyone made |
| **Get started** | Steps to connect your first device, with commands to copy |
| **Help** | These guides |

The search box at the top finds a device by name or ID; press `/` to jump to it. Your name, at the top right, opens a menu:
your account, with your password and API tokens for build machines; the theme, light, dark or your system's; and Log out.

Next: [Add a device](02-add-device.md).
