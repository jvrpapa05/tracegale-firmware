# A server run from source moves to one-click updates with one command

**Headline:** `install.sh --move` took over a server that had been started from a copy of the repository and ran it from a
release bundle instead. A backup came first. Its devices, accounts and settings were kept, and a second move was refused.
The moved server then went to the next release with one click in 48 seconds. Getting there, the test found two bugs, both
fixed before release: the server's `.env` was left readable by everyone on the machine, and for a few seconds after each
update the Server page wrongly said the server was built from source.

## What was tested

A server started with `docker compose up` in a copy of the repository has no updater, and it upgrades from a terminal with
`upgrade.sh`. Release 1.0.0-rc.25 adds a way across: unpack a release bundle in a new folder and run
`./install.sh --move <the old server folder> <backup folder>`. It:

1. checks the old folder is a server run from a copy of the repository, with its `.env`, and that the release suits its
   database;
2. pulls the release's images, named by digest, before stopping anything;
3. takes an encrypted backup of the old server;
4. copies the old server's `.env` across, and runs the same Docker volumes from the bundle;
5. starts the release, and if it doesn't start, starts the old server again.

`server/test/e2e_update.py` already tested installing from a bundle, one-click updates, going back from a broken release,
and refusing a release signed with an unknown key. It is described in
[the first report](2026-12-20-one-click-update.md). This run adds the move:

| Step | What happens |
|---|---|
| A server from a copy of the repository | Built and started as a person who cloned the repository would, with two devices |
| `install.sh --move` | Run in an unpacked 9.0.0-rc.1 bundle, pointing at that server's folder |
| One click | The moved server is updated to 9.0.0-rc.2 from its Server page |

## The setup

- The test machine in [README.md](README.md), with Docker 29.1.3. Two other long jobs were running at the same time, so the
  machine was busy throughout.
- Tracegale 1.0.0-rc.25: the code released as it, tested before its release commit.
- A local container registry (`registry:2`, pinned by digest), so nothing was published anywhere.
- The test's servers have Docker Compose projects of their own and remove everything they made at the end.

## Results

The test ran three times on 24 December 2026. The first two runs found a bug each, which was fixed before the next run.

| Run | Result |
|---|---|
| 1 | Failed after the move: the moved server's `.env` could be read by every user on the machine |
| 2 | Failed at the first one-click update: the test took a page shown in the middle of the update for its result |
| 3 | All 6 checks passed, in 19 minutes 12 seconds, most of them building and publishing releases |

The third run's checks:

| Check | Result |
|---|---|
| `install.sh` installs 9.0.0-rc.1 from its bundle, with images by digest and nothing built, and makes a backup key | Passed |
| One click moves 9.0.0-rc.1 to 9.0.0-rc.2: a backup first, every device kept, `.env` untouched, the updater replaced by the new release's | Passed, in **41 seconds** |
| A release whose server doesn't start goes back to 9.0.0-rc.2 by itself, with nothing lost | Passed, in **21 seconds** |
| A release signed by an unknown key is refused when checked, never offered, and can't be started by asking for it | Passed |
| `install.sh --move` takes over a server run from a copy of the repository: 9.0.0-rc.1 by digest, a backup first, devices, accounts and settings kept, and a second move refused | Passed |
| The moved server then goes from 9.0.0-rc.1 to 9.0.0-rc.2 with one click | Passed, in **48 seconds** |

The raw output of each run is in [data/2026-12-24-move-to-one-click-updates/](data/2026-12-24-move-to-one-click-updates/):
`e2e_update.log` for the third run, `first-run-env-readable.log` and `second-run-updater-gap.log` for the first two.

### What the first two runs found

**`.env` readable by everyone.** `install.sh` makes `.env` readable only by its owner. But each time it set a value, it
wrote a new file under the default permissions and moved it over the old one, so every install and every move ended with
`.env` readable by all users on the machine. `.env` holds no secrets by design: the server's secrets are made inside Docker
volumes, and single sign-on's secret is named by a file path. So little was exposed. It now writes the new file as private.
Servers installed before 1.0.0-rc.25 should run `chmod 600 .env` in their server folder; the upgrading notes say so.

**The Server page in the middle of an update.** At the end of an update, the updater replaces its own container, and for a
few seconds the server can't reach it. In that gap the Server page showed the text meant for a server built from source:
"Updates with one click need a server installed from a release". The test, waiting only for "Updating to" to go, took that
page as the result. A person reloading at that moment would have seen the wrong advice. The server now remembers that an
updater has answered since it started, and in the gap says "The updater isn't answering", with "this page comes back by
itself". The test waits through either text. The first run reached this step and passed it only because its timing missed
the gap.

## What it doesn't show

- **The move was tested on a fresh server with two devices,** not on a server with months of data. The move doesn't copy
  data: the release runs on the same Docker volumes, as the move checks. So the amount of data affects only the backup taken
  first, which takes longer for a bigger database.
- **One host.** The old and new folders were on the same machine, as the move requires; it doesn't move a server to another
  machine. For that, back up, then restore on the new machine.
- **A server that restarts in the gap** still shows the built-from-source text for those few seconds, since it hasn't yet
  reached the updater. The page updates itself and corrects it once the new updater answers.

## How to repeat it

On a machine with Docker and Go, from the repository:

```sh
python3 server/test/e2e_update.py
```

It takes 10 to 20 minutes and leaves nothing behind. `TG_KEEP=1` keeps the installs for a look if a check fails.
