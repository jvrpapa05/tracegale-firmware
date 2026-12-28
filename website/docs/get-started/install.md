---
icon: lucide/server
description: One command on Linux or Windows, and about five minutes.
---

# Install the server

=== ":simple-linux: Linux"

    Run this on the machine that will be the server:

    ``` sh
    curl -fsSL https://jvrpapa05.github.io/tracegale-firmware/install.sh | sudo bash
    ```

=== ":fontawesome-brands-windows: Windows"

    1. Right-click **Start** and choose **Terminal (Admin)** or **PowerShell (Admin)**.
    2. Run this:

        ``` powershell
        irm https://jvrpapa05.github.io/tracegale-firmware/install.ps1 | iex
        ```

    3. If it asks you to restart your PC, do that and run it once more.

It asks one or two questions, installs everything, and ends with a web address and a one-time code. Open the address, enter the code, and create your
account.

!!! success "It worked if"

    You see the **Overview**, with no devices yet.

!!! tip "On a rented server?"

    [Set it up on a VPS](vps.md) has every step, with or without a domain name.

## What you need

| | Linux | Windows |
|---|---|---|
| **System** | Ubuntu 22.04 to 26.04, Debian 12 or 13 | Windows 11, or Windows 10 version 2004 or newer |
| **Processor** | x86-64, 2 cores | x86-64, 2 cores |
| **Memory** | 2 GB[^size] | 8 GB |
| **Free disk** | 20 GB; 100 GB for 100,000 devices | 20 GB |
| **Good for** | Real fleets of any size | Trying it out, and a few devices on your desk |

[^size]: Measured: a 2-core, 2 GB machine answered 100,000 devices checking in over 2 minutes, and 1 core and 1 GB is
    enough for 10,000. See [sizes for other fleets](../reference/server/what-machine-it-needs.md).

## Early access

The server's packages are private until it's proven on real hardware, so for now the installer asks for a GitHub login.

1. Ask for access: open an issue titled "Early access" in the [firmware repository](https://github.com/jvrpapa05/tracegale-firmware/issues).
2. On GitHub, make a **token (classic)** with only `read:packages` and an end date.
3. Give the installer your GitHub name and that token.

!!! warning "Never use a token that can write packages"

    It's kept in a file on the server, where anyone who breaks in can read it.

## Keep the backup key safe

The installer makes a key for your backups, and shows how to see it. Copy it into your password manager, then delete it from the server.

!!! danger "Without this key, no backup can be restored"

    Anyone who has both the key and a backup can read everything in it.

## Questions

??? question "What does it change on my machine?"

    === "Linux"

        | What | Where |
        |---|---|
        | Docker, if it's missing | From your system's packages, or Docker's own installer |
        | Tracegale | `/opt/tracegale` |
        | A backup every night at 3:15 | `/var/backups/tracegale` |
        | Caddy, only if you open the web app on the internet | `/etc/caddy/Caddyfile` |

    === "Windows"

        | What | Where |
        |---|---|
        | Windows' own Linux (WSL), if it's off | Windows |
        | A Linux just for Tracegale; others you have stay as they are | `Tracegale`, in `wsl --list` |
        | A task that starts it with Windows | `Tracegale`, in Task Scheduler |
        | Ports 8443 and 8883, only if your devices may connect | Windows' firewall |

    You can read the whole [Linux script](https://jvrpapa05.github.io/tracegale-firmware/install.sh) and
    [Windows script](https://jvrpapa05.github.io/tracegale-firmware/install.ps1) first.

??? question "What do its questions mean?"

    === "Linux"

        | It asks | What your answer does |
        |---|---|
        | Name or IP address | Your devices connect to it. No name yet? Use the IP address; you can [add a name later](vps.md#when-you-get-a-domain) |
        | Open the web app on the internet, or to your network? | **Y:** you open it from any computer there. **N:** on the server only, and from elsewhere through SSH |

    === "Windows"

        | It asks | What your answer does |
        |---|---|
        | Open this PC to other devices on your network? | **Y:** boards on your network can connect to it. **N:** only this PC can use it. To change it, run the same command again |

??? question "It stopped halfway"

    It says why. Once that's solved, run the same command again: it goes on from there.

??? question "Did the code run out?"

    It works once, for an hour. Run the same command again for a new one.

??? question "Why does the browser warn about the certificate?"

    The server makes its own. Continue to the site. A [reverse proxy](../guides/remote-access.md) can give it a public one.

??? question "How do I remove it?"

    === "Linux"

        This deletes Tracegale with all its data:

        ``` sh
        cd /opt/tracegale && sudo docker compose down -v
        sudo rm -r /opt/tracegale /etc/cron.d/tracegale
        ```

        Your backups stay in `/var/backups/tracegale`.

    === "Windows"

        This deletes Tracegale with all its data and backups. In PowerShell, opened as administrator:

        ``` powershell
        powershell -ExecutionPolicy Bypass -File "$env:ProgramFiles\Tracegale\uninstall.ps1"
        ```

??? question "Can I install it by hand?"

    Yes, on any Linux with Docker: [install from a release's bundle](../reference/server/upgrade.md#with-one-click).

## The ports

| Port | For | Open to |
|---|---|---|
| **8443** | Devices, over HTTPS | The network |
| **8883** | Devices, over MQTT | The network |
| **8444** | The web app and the API | What you chose in the installer |

[Next: Getting started](getting-started.md){ .md-button .md-button--primary }
