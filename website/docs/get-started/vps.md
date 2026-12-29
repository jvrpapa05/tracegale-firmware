---
icon: lucide/cloud
description: From an empty rented server to a running Tracegale, step by step, with or without a domain name.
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
| **System** | Ubuntu 26.04 or 24.04, x86-64 |
| **Login** | An SSH key, if your provider offers it, and not a password |
| **Size** | 2 cores, 2 GB of memory and a 20 GB SSD. [Sizes for large fleets](../reference/server/what-machine-it-needs.md) |

## Do you have a domain?

A domain is a name such as `fleet.example.com` that leads to your server. You can start without one, and [add it later](#when-you-get-a-domain).

| | With a domain | No domain yet |
|---|---|---|
| **The web app is at** | `https://<your-domain>` | `https://<your-ip>` |
| **Devices connect to** | The name | The IP address |
| **If you move to another VPS** | Devices follow the name | Devices keep looking for the old address |
| **Good for** | Real devices | Trying it out, and devices on your desk |

## 1. Get the address

Choose yours here, and the other steps follow.

=== "With a domain"

    Where you manage your domain, add an **A record** for a name such as `fleet.example.com`, with the VPS's IP address.

    In every step, put that name in place of `<your-domain>`, and the IP address in place of `<your-ip>`.

=== "No domain yet"

    Find the VPS's **public IP address** on your provider's website.

    In every step, put it in place of `<your-ip>`.

    !!! warning "Get a domain before devices leave your desk"

        Devices remember the address they were built with. Changing it later on devices in the field is hard.

## 2. Open only these ports

Use the firewall on **your provider's website**, and turn on two-factor login for your account there: whoever gets into it controls the VPS.

| Port | For | Open to |
|---|---|---|
| **22** | You, over SSH | Your own address, if it doesn't change |
| **80, 443** | The web app, and its certificate | Everyone |
| **8443** | Devices, over HTTPS | Everyone |
| **8883** | Devices, over MQTT | Everyone, if you use MQTT |

!!! warning "Don't rely on `ufw`"

    Docker opens its ports past it: with `ufw` closing them, 8443 and 8883 still answered in our test.

## 3. Secure the VPS

A new server gets its first login attempts from strangers soon after it's online, so do this before you install anything.

Your provider gave you a password for the VPS. On your own computer, in a terminal or PowerShell, log in with it:

``` sh
ssh root@<your-ip>
```

| You see | Do this |
|---|---|
| `Are you sure you want to continue connecting` | Type `yes`. It asks only the first time |
| `password:` | Enter the VPS's password. Nothing shows while you type |
| `root@...:~#` | You're in |

??? question "Is your user not `root`?"

    Some providers give you another one, such as `ubuntu`. Use it in place of `root` everywhere on this page.

### Install updates

On the VPS, run these. From then on, security updates install themselves:

``` sh
sudo apt update && sudo apt upgrade -y
sudo apt install -y unattended-upgrades
sudo reboot
```

| You see | Do this |
|---|---|
| `What do you want to do about modified configuration file sshd_config?` | Type `2` and press Enter: **keep the local version**. Your provider changed that file, often so that you can log in |
| `debconf: unable to initialize frontend` | Nothing, it's harmless |
| `unattended-upgrades is already the newest version` | Nothing, you have it already |
| `Connection to ... closed` | That's the restart. Wait a minute |

### Log in with a key

A key can't be guessed, as a password can. On **your own computer**, make one:

``` sh
ssh-keygen -t ed25519
```

| You see | Do this |
|---|---|
| `Enter file in which to save the key` | Press Enter |
| `already exists. Overwrite (y/n)?` | Type `n`. You have a key, so use that one |
| `Enter passphrase` | Choose a password for the key itself, or press Enter for none |

Put its public half on the VPS:

=== "Windows"

    ``` powershell
    type $env:USERPROFILE\.ssh\id_ed25519.pub | ssh root@<your-ip> "mkdir -p -m 700 ~/.ssh && cat >> ~/.ssh/authorized_keys"
    ```

=== "Linux or macOS"

    ``` sh
    ssh-copy-id root@<your-ip>
    ```

It asks for the VPS's password. Then check that the key works:

``` sh
ssh -o PasswordAuthentication=no root@<your-ip>
```

| You see | What it means |
|---|---|
| `root@...:~#` | The key works |
| `Enter passphrase for key` | It works too. Enter the key's own password, not the VPS's |
| `Permission denied` | The key isn't on the VPS. **Stop here,** and put it there again |

### Turn off password logins

Only if the key works. On the VPS, in the window that you're logged in with:

``` sh
echo "PasswordAuthentication no" | sudo tee /etc/ssh/sshd_config.d/00-keys-only.conf
sudo systemctl reload ssh
sudo sshd -T | grep -i passwordauthentication
```

!!! success "It worked if"

    The last line says `passwordauthentication no`, and you can log in from a **second window**. Keep the first one open until you've tried.

??? question "Locked out?"

    Your provider's website has a console that needs no SSH. There, remove `/etc/ssh/sshd_config.d/00-keys-only.conf` and run `sudo systemctl restart ssh`.

## 4. Install Tracegale

Log in to the VPS:

=== "With a domain"

    ``` sh
    ssh root@<your-domain>
    ```

=== "No domain yet"

    ``` sh
    ssh root@<your-ip>
    ```

Then run:

``` sh
curl -fsSL https://jvrpapa05.github.io/tracegale-firmware/install.sh | sudo bash
```

=== "With a domain"

    | You see | Do this |
    |---|---|
    | `Name or IP address [...]:` | Type `<your-domain>` and press Enter |
    | `Open the web app on the internet` | Type `y` and press Enter |

=== "No domain yet"

    | You see | Do this |
    |---|---|
    | `Name or IP address [...]:` | If your VPS's public IP address is in the brackets, press Enter. If not, type it |
    | `Open the web app on the internet` | Type `y` and press Enter |

| Then you see | What it means |
|---|---|
| `Installing Docker` | The longest wait. The seconds count up while it works |
| `!! Getting the newest release`, in red | Only during [early access](install.md#early-access): it asks for your GitHub name and token next. The token stays hidden while you paste it |
| `ok` in front of a line | That step is done |
| `Tracegale is running.` | It's finished. Below it are the web address and a one-time code |

!!! warning "Keep the code and the token to yourself"

    Leave them out when you show this output to anyone.

??? question "Does nothing happen when you press Enter?"

    Press **Ctrl+C** and run the same command again. If it happens again, download the installer first:

    ``` sh
    curl -fsSL https://jvrpapa05.github.io/tracegale-firmware/install.sh -o tracegale.sh && sudo bash tracegale.sh
    ```

## 5. Create your account

=== "With a domain"

    Open `https://<your-domain>`, enter the code, and choose a username and a password.

=== "No domain yet"

    Open `https://<your-ip>`, enter the code, and choose a username and a password.

    The address has a certificate that browsers trust. It lasts six days and renews itself, so **keep ports 80 and 443 open**.

!!! success "It worked if"

    You see the **Overview**, with no devices yet.

??? question "The address doesn't answer?"

    Check that it leads to the VPS, and that ports 80 and 443 are open at your provider. The certificate comes by itself once both are right.

??? question "Would you rather not have the web app on the internet?"

    Answer **N** to that question, and close ports 80 and 443. On your own computer, in a terminal or PowerShell, run this with your VPS's name or IP
    address, and leave it open:

    ``` sh
    ssh -L 8444:localhost:8444 root@<your-ip>
    ```

    The web app is then at `https://localhost:8444`, for you alone. The browser warns about its certificate; continue to the site. Tools that
    upload firmware need the same connection.

    Changed your mind? Run the installer again with `--web yes`, as in [When you get a domain](#when-you-get-a-domain).

## 6. Keep the backup key safe

Without it, no backup can be restored. On the VPS, copy everything this shows into your password manager:

``` sh
sudo cat /opt/tracegale/tracegale-backup.key
```

Then delete it from the VPS:

``` sh
sudo rm /opt/tracegale/tracegale-backup.key
```

## When you get a domain

1. Add an **A record** for it with the VPS's IP address.
2. On the VPS, run this with your own name, and answer **Y**:

    ``` sh
    curl -fsSL https://jvrpapa05.github.io/tracegale-firmware/install.sh |
      sudo bash -s -- --name <your-domain>
    ```

The web app is then at `https://<your-domain>`, and your account and devices stay as they are.

| Devices | What to do |
|---|---|
| **You have already** | Nothing. They go on with the IP address, as long as the VPS keeps it |
| **New ones** | Download the enrollment key's build file again, and build with it. It has the new name |

## Before you add real devices

- [ ] Use a domain
- [ ] Restart the VPS once with `reboot`. Tracegale comes back by itself, within a minute or so
- [ ] Copy the backups in `/var/backups/tracegale` to another place now and then: if the VPS is gone, so are those on it
- [ ] Later versions show up on the **Server** page, and install with one click

??? question "Moving a server you already have?"

    Install Docker on the new machine, [take the release out of its image](../reference/server/upgrade.md#with-one-click), and in place of `./install.sh`,
    [restore your backup](../reference/server/restore.md). Your devices come back with the credentials they have.

[Next: Getting started](getting-started.md){ .md-button .md-button--primary }
