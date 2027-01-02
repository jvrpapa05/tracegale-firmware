# A lost server comes back from the copy in a storage and the backup key

**Headline:** With 1.1.0, a server copies its backups to a storage service by itself. In a test the whole machine's data was deleted after such a copy: the installation, its settings, its database and every local backup. On
a new installation, two files from the storage and the backup key brought back the server with all its devices, accounts and settings. The test found two faults first, and both are mended in 1.1.0.

## What was tested

All of it as a person would do it, through the web app and with the scripts that come with a release:

1. Install a release, add devices, and update it with one click to the next release.
2. Set up copies on the **Backups** tab, with a key that can only write. First with a wrong secret, and with an address in the server's own network that nobody had allowed.
3. Click **Back up now**, and wait until the copy is in the storage.
4. Delete the server: its containers and volumes, its folder with the settings, and the folder with the backups.
5. Unpack the release in another folder, fetch the two files from the storage, and run `restore.sh` with the backup key.

Then the restored settings were looked at as an attacker would. Someone who took over the old server could have put a false file in the storage, so 2,200 hostile files of settings went through `restore.sh`'s check, and then into the real Docker Compose.

## Results

| What | Result |
|---|---|
| Address in the server's own network | Refused, until it's allowed on the machine itself |
| Wrong secret | Told at once, and nothing saved |
| Copy | In the storage right after the click, the same to the last byte |
| Settings in the storage | Encrypted |
| Devices after the restore | All there |
| Accounts | Log in with their old passwords. Logins from before the restore don't count any more |
| Updates with one click | Work in the new folder |
| Copies after the restore | Paused until someone clicks **Go on**, in case the old server still runs |
| Hostile settings | None of 2,200 files planted a setting. Of the first 300 random ones, 79 would have without the check |

The same run also covered the one-click updates: 71 seconds to the next release, and 86 seconds to go back by itself from a release that doesn't start.

## What it found

**The settings couldn't be opened.** `restore.sh` asked the backup container for a command that it didn't have, so a server with nothing left but its copy couldn't be restored. Every smaller test had passed. A check that takes no time now compares what the
scripts ask for with what the container knows.

**False settings would have been believed.** The server needs the public half of the backup key to encrypt, and that's enough to write a false file of settings. On the new machine those decide what Docker runs and whose updates are trusted. `restore.sh` now
takes only Tracegale's own settings from a storage, never those two kinds, and shows what it left out. The first version of this check still let one trick through, two lines that Compose reads as one, which the hostile files brought to light.

Two runs stopped for mistakes of the test itself. Both are in the data.

## The setup

- **Machine:** [the test machine](README.md), in two folders, one after the other.
- **Storage:** a stand-in, Versity's S3 gateway in a container. It checks signatures and rights as the real services do.
- **Releases:** four made for the test from 1.1.0's code, signed with a key of their own, in a registry of their own that asks for a login.

## What it doesn't show

- **Real accounts at Amazon, Google or Backblaze.** Google above all: it doesn't describe one detail of these signatures, so only an account of yours can prove it. The web app tries the bucket before it saves, and says what's wrong.
- **Another real machine.** The new installation was on the same one.
- **A large fleet.** The test's backup was small. 100,000 devices make one of about 10 GB, by the size of real records.
- **A false backup.** Encryption hides what's in a backup, but doesn't prove who made it. After a break-in, restore a copy from before it.

## How to repeat it

`python3 server/test/e2e_update.py`, on a machine with Docker. The hostile settings: `python3 hostile-settings.py server/restore.sh` for random ones, and with `lines 1000` after it for lines that try to join. The script and the logs are in
[`data/2027-01-02-lost-server/`](data/2027-01-02-lost-server/).
