# Getting started
<!-- order: 1 -->
<!-- icon: lucide/compass -->
<!-- summary: Create the first account, log in, and find your way around. -->

## Create the first account

1. On the server, in Tracegale's `server` folder, get a one-time setup code:

```sh
docker compose exec server /tracegale setup-code
```

2. Open Tracegale in a browser. You'll see **Set up Tracegale**.
3. Enter the code, choose a username and a password of at least 12 characters, and choose **Create account**.

![The setup page. The setup code goes in the outlined box.](images/setup.png)

> The code works once, for an hour. Run the command again for a new one. The setup page closes for good once an account exists.

## Find your way around

The **Overview** shows how your fleet is doing. Each number opens the list behind it.

![The Overview. The numbers across the top summarise the last 14 days.](images/overview.png)

| Section | What it's for |
|---|---|
| **Overview** | The fleet's health at a glance |
| **Devices** | Which devices are online, and everything about each one |
| **Issues** | Crashes grouped by cause, with backtraces |
| **Logs** and **Metrics** | What devices logged and measured |
| **Updates** | Send signed firmware, a few devices at a time |
| **Symbol files** | Each build's ELF file, which decodes its crashes |
| **Enrollment keys** | Let devices add themselves |
| **Members** and **Audit log** | For administrators: who can log in, and who did what |
| **Server** | For server administrators: the version, and updating it |
| **Get started** | Connect your first device, with commands to copy |

Server administrators also see a **Server** panel at the top of the Overview: free disk, the database's size, the last backup,
devices online in every project, and the server's memory and CPU. A tile turns amber, then red, when it needs you, such as a
disk nearly full or no backup in two days. Nobody else sees it.

### Keep the server up to date

**Server**, in the sidebar, shows the version this server runs. How it updates depends on how it was installed:

| Installed | To update |
|---|---|
| From a copy of the source | `./upgrade.sh <version> <backup folder>` on the server, as the page says. It backs up first. To update with one click instead, move it to a bundle install once with `./install.sh --move`: the server guide, "Move to one-click updates" |
| From a release bundle | **Check now**, then **Update now**. It backs up first, shows each step, and goes back by itself if the new version doesn't start |

Only server administrators see this page, and every update is in the audit log.

> [!TIP]
> Press `/` to jump to the search box, which finds a device by name or ID. Your name, at the top right, opens your account, API tokens, the light or dark theme, and **Log out**.

Next: [Add devices](02-add-device.md).
