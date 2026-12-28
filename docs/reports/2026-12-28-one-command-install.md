# One command installs the server, on Linux and on Windows

**Headline:** One command and two answers set up a Tracegale server on an empty machine in about two minutes, on Ubuntu 22.04 and
24.04 and Debian 12 and 13. On a real Windows the same command, for PowerShell, made its own Linux, kept the server running with
no window open, and removed everything again when asked.

## What was tested

The pages [Install the server](https://jvrpapa05.github.io/tracegale-firmware/get-started/install/) and
[Set it up on a VPS](https://jvrpapa05.github.io/tracegale-firmware/get-started/vps/) promise that one command does it. So the test
reads the commands from those pages, runs them on empty machines, and types a person's answers at the questions. If a page is
changed to something that doesn't work, the test fails.

| Machine | What a person does there |
|---|---|
| **A rented server**, Ubuntu 24.04 | Follows the VPS page: a domain name, the web app on the internet with HTTPS, the backup key, a restart |
| **A machine at home**, on each of the four systems | Presses Enter at both questions: the machine's own address, and the web app open to the home network |
| **A server with a web site on it already**, Debian 12 | Gives a name; the web site that was there must go on working |
| **A Windows PC** | Runs the PowerShell command, with devices allowed to connect |

## The setup

- **Linux:** containers with systemd and SSH, 2 cores, 2 GB of memory and a Docker of their own, on [the test machine](README.md).
- **Windows:** a virtual machine at GitHub with Windows Server 2025 (build 26100), PowerShell 5.1 and WSL 3.0.5.
- **What was installed:** Tracegale 1.0.0-rc.42's published images, from a registry with exact copies, checked by digest. The installers are
  the ones first published with 1.0.0-rc.43.

## Results

### Linux: 12 of 12 checks passed

| Check | Result |
|---|---|
| A bad name, a port in use, or no one there to answer stops the installer with a reason, before it changes anything | Passed |
| The VPS page: one command and four answers, one of them a wrong token first | Passed, in **118 seconds** |
| The first account is created at the server's HTTPS address, and the audit log has the person's own address, not the proxy's | Passed |
| From outside, the page's ports answer, and the web app's own port doesn't | Passed |
| A backup at once, another as the nightly job makes it, and the backup key shown and deleted with the page's commands | Passed |
| After a restart of the machine, everything is back by itself | Passed, in **33 seconds** |
| The same command again on a finished server changes nothing | Passed |
| At home, Ubuntu 24.04 and 22.04, Debian 12 and 13 | Passed, in **110, 109, 76 and 83 seconds** |
| Beside a web site that the machine already had | Passed |

### Windows: 9 of 9 checks passed

| Check | Result |
|---|---|
| It makes a Linux for Tracegale, installs Docker in it, and says that the private packages need a login | Passed |
| Run again, it goes on from there, and ends with a code for the first account | Passed, in **107 seconds** |
| The web app opens in Windows | Passed |
| Devices reach their two ports at the PC's own address, and the web app isn't open there | Passed |
| Two and a half minutes with no window open: it still runs | Passed |
| Its Linux is shut down, and the scheduled task alone starts everything | Passed, in **13 seconds** |
| `wsl --shutdown` while the task runs: it comes back by itself | Passed, in **7 seconds** |
| Run again on a finished server, it changes nothing | Passed |
| The uninstaller leaves no Linux, task, firewall rule or port behind | Passed |

The raw output is in [data/2026-12-28-one-command-install/](data/2026-12-28-one-command-install/).

### What the test found first

- **An empty web server file, reported as "ok".** The step that sets up HTTPS lost the server's name, wrote an empty file and went on.
  Each step now stops at its first failure.
- **"This system has no Caddy package", where it has one.** A check stopped reading early, which counted as a failure.
- **Pasted commands swallowed.** `install.sh`, `backup.sh` and `upgrade.sh` read what was pasted after them, so those commands never ran.
- **A question to nobody.** In Windows' Linux, the installer waited for an answer although no one was there.

## What it doesn't show

- **The very first time on a Windows without WSL,** which needs a restart of the PC. The virtual machine had WSL already, and can't restart
  in the middle of a test. The task was started by hand there, where a PC starts it with Windows.
- **Windows 10 and 11 themselves.** Windows Server 2025 shares its core with Windows 11, but it isn't the same.
- **A device on the network reaching a Windows PC through its firewall.** The test connected from the PC itself.
- **A public certificate.** Caddy made its own for the test's name, since no one can give one for `fleet.example.com`.
- **A real rented server.** Providers differ in their firewalls and first settings.

## How to repeat it

On Linux with Docker, in the repository:

```sh
python3 scripts/install_test.py
```

It takes about 20 minutes and removes everything it made. The Windows test is `scripts/install_test.ps1`, run by
`.github/workflows/windows-install.yml`.
