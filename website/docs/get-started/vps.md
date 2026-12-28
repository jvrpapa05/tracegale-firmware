---
icon: lucide/cloud
description: From an empty rented server to a web address with HTTPS, step by step.
---

# Set it up on a VPS

A VPS is a small server that you rent. Your devices can reach it from anywhere, so nothing in your own network has to be opened.

``` mermaid
flowchart LR
    D[Your devices] -- "8443, 8883" --> T[Tracegale]
    P[You] -- "443, HTTPS" --> T
```

## What to rent

| | |
|---|---|
| **System** | Ubuntu 24.04, x86-64 |
| **Size** | 2 cores, 2 GB of memory and a 20 GB SSD. [Sizes for large fleets](../reference/server/what-machine-it-needs.md) |
| **Name** | A domain name of your own, such as `fleet.example.com` |

Use your own name in place of `fleet.example.com` in every step.

## 1. Point the name at it

Where you manage your domain, add an **A record** for `fleet.example.com` with the VPS's IP address.

!!! tip "Use a name, not the address"

    Devices remember it. With a name, you can move to another server later, and they follow.

## 2. Open the ports

Use the firewall on **your provider's website**:

| Port | For | Open to |
|---|---|---|
| **22** | You, over SSH | Your own address, if it doesn't change |
| **80, 443** | The web app | Everyone |
| **8443** | Devices, over HTTPS | Everyone |
| **8883** | Devices, over MQTT | Everyone, if you use MQTT |

!!! warning "Don't rely on `ufw`"

    Docker opens its ports past it: with `ufw` closing them, 8443 and 8883 still answered in our test.

## 3. Install Tracegale

Log in to the VPS:

``` sh
ssh root@fleet.example.com
```

Then run:

``` sh
curl -fsSL https://jvrpapa05.github.io/tracegale-firmware/install.sh | sudo bash
```

| It asks | Answer |
|---|---|
| Name or IP address | `fleet.example.com` |
| Open the web app on the internet? | **Y** |
| GitHub name and token | Only during [early access](install.md#early-access) |

It takes a few minutes, and ends with a web address and a one-time code.

## 4. Create your account

Open `https://fleet.example.com`, enter the code, and choose a username and a password.

!!! success "It worked if"

    You see the **Overview**, with no devices yet.

??? question "The address doesn't answer?"

    Check that the name leads to the VPS, and that ports 80 and 443 are open at your provider. The certificate comes by itself once both are right.

??? question "Would you rather not have the web app on the internet?"

    Answer **n** to that question, and close ports 80 and 443. On your own computer, run this and leave it open:

    ``` sh
    ssh -L 8444:localhost:8444 root@fleet.example.com
    ```

    The web app is then at `https://localhost:8444`, for you alone. The browser warns about its certificate; continue to the site. Tools that
    upload firmware need the same connection.

## 5. Keep the backup key safe

Without it, no backup can be restored. Copy everything this shows into your password manager:

``` sh
sudo cat /opt/tracegale/tracegale-backup.key
```

Then delete it from the VPS:

``` sh
sudo rm /opt/tracegale/tracegale-backup.key
```

## Before you add real devices

- [ ] Restart the VPS once with `reboot`. Tracegale comes back by itself, within a minute or so
- [ ] Copy the backups in `/var/backups/tracegale` to another place now and then: if the VPS is gone, so are those on it
- [ ] Later versions show up on the **Server** page, and install with one click

??? question "Moving a server you already have?"

    Install Docker on the new machine, [take the release out of its image](../reference/server/upgrade.md#with-one-click), and in place of `./install.sh`,
    [restore your backup](../reference/server/restore.md). Your devices come back with the credentials they have.

[Next: Getting started](getting-started.md){ .md-button .md-button--primary }
