# One command installs the server, on Linux and on Windows

**Headline:** One command and two answers set up a Tracegale server on an empty machine in about a minute and a half, on Ubuntu 22.04,
24.04 and 26.04 and Debian 12 and 13. Without a domain name, the web app opens at the server's IP address, with a certificate that browsers
trust. On a real Windows the same command, for PowerShell, kept the server running with no window open, and came back each of the 15 times
that its Linux was shut down.

## What was tested

The pages [Install the server](https://jvrpapa05.github.io/tracegale-firmware/get-started/install/) and
[Set it up on a VPS](https://jvrpapa05.github.io/tracegale-firmware/get-started/vps/) promise that one command does it. So the test
reads the commands from those pages, runs them on empty machines, and types a person's answers at the questions. If a page is
changed to something that doesn't work, the test fails.

| Machine | What a person does there |
|---|---|
| **A rented server with a domain name**, Ubuntu 24.04 | Follows the VPS page: the web app on the internet with HTTPS, the backup key, a restart |
| **The same without a domain name** | Secures the server first: a key in place of the password, and updates. Then gives only the IP address, and adds a domain name later |
| **The same, but not on the internet** | Opens the web app through SSH, and changes their mind later |
| **A machine at home**, on each of the five systems | Presses Enter at both questions: the machine's own address, and the web app open to the home network |
| **A server with a web site on it already**, Debian 12 | Gives a name; the web site that was there must go on working |
| **A Windows PC** | Runs the PowerShell command, with devices allowed to connect |

## The setup

- **Linux:** containers with systemd and SSH, 2 cores, 2 GB of memory and a Docker of their own, on [the test machine](README.md). They have
  no `cron`, as on some small systems.
- **Certificates:** from Pebble, the test server that Let's Encrypt makes for this. It answered under Let's Encrypt's name, and checked the
  machines' ports 80 and 443 as the real one does.
- **Windows:** a virtual machine at GitHub with Windows Server 2025 (build 26100), PowerShell 5.1 and WSL 3.0.5.
- **What was installed:** Tracegale 1.0.0-rc.43's published images, from a registry with exact copies, checked by digest.

## Results

### Linux: 18 of 18 checks passed

| Check | Result |
|---|---|
| A bad name, a port in use, or no one there to answer stops the installer with a reason, before it changes anything | Passed |
| The VPS page: one command and four answers, one of them a wrong token first | Passed, in **83 seconds** |
| The first account is created at the server's HTTPS address, and the audit log has the person's own address, not the proxy's | Passed |
| From outside, the page's ports answer, and the web app's own port doesn't | Passed |
| A backup at once, another as the nightly job makes it, and the backup key shown and deleted with the page's commands | Passed |
| After a restart of the machine, everything is back by itself | Passed, in **33 seconds** |
| The same command again on a finished server changes nothing | Passed |
| Securing the server: the key works, passwords are refused, updates install themselves, and the key still works after a restart | Passed |
| Without a domain: the web app is at the IP address, with a certificate that a browser trusts | Passed, in **102 seconds** |
| A domain added later with one command: the web app opens there and at the IP address, the account is still there, and devices are answered under both | Passed |
| With the web app kept off the internet, only the devices' ports are open, and the page's SSH connection leads to it | Passed |
| Run again with `--web yes`, the installer opens it | Passed |
| At home, Ubuntu 24.04, 26.04 and 22.04, Debian 12 and 13 | Passed, in **104, 87, 98, 82 and 78 seconds** |
| Beside a web site that the machine already had | Passed |

### Windows: 10 of 10 checks passed

| Check | Result |
|---|---|
| It makes a Linux for Tracegale, installs Docker in it, and says that the private packages need a login | Passed |
| Run again, it goes on from there, and ends with a code for the first account | Passed, in **100 seconds** |
| The web app opens in Windows | Passed |
| Devices reach their two ports at the PC's own address, and the web app isn't open there | Passed |
| Two and a half minutes with no window open: it still runs | Passed |
| Its Linux is shut down, and the scheduled task alone starts everything | Passed, in **13 seconds** |
| `wsl --shutdown` five times, right after a start and up to a minute later: it comes back by itself | Passed, in **9 to 14 seconds** |
| Run again on a finished server, it changes nothing | Passed |
| Another answer about the network: N closes the devices' ports, Enter keeps that, and Y opens them again | Passed |
| The uninstaller leaves no Linux, task, firewall rule or port behind | Passed |

The raw output is in [data/2026-12-28-one-command-install/](data/2026-12-28-one-command-install/).

### What a real server found

On 2026-12-29, someone ran the page's command on a rented server with Ubuntu 26.04, and **the first question never took their answer**. That
system has a new `sudo`, written in Rust. With a script piped into it, it pauses a program that reads the keyboard, and wakes up only the
script itself. The installer read each answer in a child of the script, which stayed paused.

The test had missed it: that `sudo` can't run in a container on the test machine, so a stand-in had taken its place, which this report should
have said. The installer now reads its answers in the script itself. The test has the real `sudo` and a login shell, and fails with the
installer as it was. On that server, the rest of the installation then went through: the web app opened at its IP address with a trusted
certificate, and only the ports on the page were open.

### What the test found first

- **A backup that would never have run.** Ubuntu 26.04 can come without `cron`, though the folder for its jobs is there. The nightly backup
  was written into it, and nothing would have started it. The installer now adds `cron`.
- **A Windows PC that didn't come back.** In one of three runs, the server was still away four minutes after its Linux was shut down. The
  log didn't say why. The script that keeps it running asked for the Linux's address only once, and closed the devices' ports if there was no
  answer yet. It now asks until it knows. Since then it came back 15 times out of 15, in three runs.
- **A new name that devices didn't see.** After a domain was added, the server went on showing its old certificate until its front door
  restarted. The installer now restarts it.
- **An empty web server file, reported as "ok".** The step that sets up HTTPS lost the server's name, wrote an empty file and went on.
  Each step now stops at its first failure.
- **Pasted commands swallowed.** `install.sh`, `backup.sh` and `upgrade.sh` read what was pasted after them, so those commands never ran.
- **A question to nobody.** In Windows' Linux, the installer waited for an answer although no one was there.

## What it doesn't show

- **The very first time on a Windows without WSL,** which needs a restart of the PC. The virtual machine had WSL already, and can't restart
  in the middle of a test. The task was started by hand there, where a PC starts it with Windows.
- **Windows 10 and 11 themselves.** Windows Server 2025 shares its core with Windows 11, but it isn't the same.
- **A device on the network reaching a Windows PC through its firewall.** The test connected from the PC itself.
- **A renewal by the real Let's Encrypt.** A rented server got its first certificate for a plain IP address on 2026-12-29, trusted from
  outside. It lasts six days, so the first renewal is still to come.
- **Every provider.** One real rented server has run it, with Ubuntu 26.04. Providers differ in their firewalls and first settings.

## How to repeat it

On Linux with Docker, in the repository:

```sh
python3 scripts/install_test.py
```

It takes about 30 minutes and removes everything it made. The Windows test is `scripts/install_test.ps1`, run by
`.github/workflows/windows-install.yml`.
