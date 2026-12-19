# One click updates a server, and a bad release puts itself back

**Headline:** a server installed from a release bundle moved to the next release with one click on its Server page in
42 seconds, with a backup taken first, every device kept and the operator's settings untouched. A release whose server
wouldn't start went back to the version before by itself in 16 seconds, with nothing lost. A release signed with a key the
server doesn't trust was refused, and couldn't be started even by asking for it directly.

## What was tested

Someone who runs a Tracegale server shouldn't need a terminal to keep it up to date. A server installed from a release
bundle has an updater: a small program in a container of its own, the only part of the server that can start and stop the
others, with no network. When a server administrator presses **Update now** on the Server page, it:

1. checks the new release's manifest against the release keys built into the server, and refuses anything else;
2. takes an encrypted backup;
3. pulls the new release's images, each named by its digest in the signed manifest;
4. replaces the install's files, except the operator's own settings in `.env`;
5. starts the new version, and checks it answers with the version it should;
6. if it doesn't, puts the old files back and starts the old version again, as long as the database hasn't been changed.

The test, `server/test/e2e_update.py`, builds four releases of the code under test, publishes them to a container registry
of its own on the test machine, signed with a release key of its own, and installs the first from its bundle the way an
operator would. Then:

| Release | What it is |
|---|---|
| 9.0.0-rc.1 | Installed with `install.sh`, from its bundle: nothing is built on the server |
| 9.0.0-rc.2 | A good release, applied with one click on the Server page |
| 9.0.0-rc.3 | A broken release: its server stops at once |
| 9.0.0-rc.4 | A release signed with a different key, as a forged one would be |

## The setup

- The test machine in [README.md](README.md), with Docker 29.1.
- Tracegale at commit `1482c33`: the code of 1.0.0-rc.15, which ships the updater, plus a fix to the test's own cleanup.
- A local container registry (`registry:2`, pinned by digest), so nothing was published anywhere.
- The test's install has a Docker Compose project of its own, `tgupdate-e2e`, and removes everything it made at the end.

## Results

All 4 checks passed, in 9 minutes 29 seconds, most of them building and publishing the four releases:

| Check | Result |
|---|---|
| `install.sh` installs 9.0.0-rc.1 from its bundle, with images by digest and nothing built, and makes a backup key | Passed |
| One click on the Server page moves 9.0.0-rc.1 to 9.0.0-rc.2: a backup first, every device kept, `.env` untouched, and the updater replaced by the new release's | Passed, in **42 seconds** |
| A release whose server doesn't start goes back to 9.0.0-rc.2 by itself, with nothing lost | Passed, in **16 seconds** |
| A release signed by an unknown key is refused when checked, never offered, and can't be started by asking for it | Passed |

The raw output is in [data/2026-12-20-one-click-update/](data/2026-12-20-one-click-update/e2e_update.log).

The 42 seconds include the backup and pulling the new images from a registry on the same machine; pulling over the
internet adds however long the images take to download.

## What it doesn't show

- **No release has been published yet.** The test publishes to a registry on the test machine. Until Tracegale's images
  are published, servers are installed from source and upgrade with `upgrade.sh`, which also takes a backup first.
- **Going back works only while the database is unchanged.** If a new version has already moved the database to a newer
  version and then fails, the updater stops rather than run an older server against a newer database, and says so; the
  backup taken first restores it. The test's broken release fails before touching the database.
- **One machine, one update path.** Each step from one release to the next was tested; a jump over several releases at
  once is limited by each release's `min_from`, which this test didn't exercise.
- **The updater holds Docker's socket**, which is as good as root on the machine. It has no network, accepts only "check"
  and "move to the release found", and trusts nothing a release key didn't sign; see T24 in
  [the threat model](../security/threat-model.md).

## How to repeat it

On a machine with Docker and Go, from the repository:

```sh
python3 server/test/e2e_update.py
```

It takes about 10 to 15 minutes, and leaves nothing behind. `TG_KEEP=1` keeps the install
for a look if a check fails.
