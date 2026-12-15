# Deploying from CI

Your CI can upload each firmware build to Tracegale and roll it out to a set of test devices, such as a hardware-in-the-loop
bench, with nothing copied by hand. Tracegale ships two GitHub Actions for it, and a workflow to start from:

| | What it does |
|---|---|
| [`actions/deploy`](../../actions/deploy/action.yml) | Uploads a signed image and starts a rollout to one cohort, which replaces the previous build's. Finishes once the rollout has started. |
| [`actions/status`](../../actions/status/action.yml) | Reports what each device in a rollout did: installed, still downloading, or failed and why. |
| [`actions/examples/tracegale-deploy.yml`](../../actions/examples/tracegale-deploy.yml) | A workflow that builds, signs and deploys on every push to `main`. Copy it into your firmware's repository. |

Both actions run [`actions/tracegale_deploy.py`](../../actions/tracegale_deploy.py), which needs only Python 3.8, so any
other CI can run it the same way.

**Neither action waits for the devices.** A rollout runs for as long as the devices take to check in and download, and
whether an outcome is a pass is for your tests to decide: a test of a bad image passes when the device refuses it. The status
action reports without judging, and its outputs and JSON file are there for your tests to check.

## How it fits together

```
 push to main
     |
     v
 CI: build, sign with the test key  ──>  actions/deploy  ──>  Tracegale server  ──>  devices in the cohort "test-bench"
                                                                    ^                 check in, download, install
 your bench tests, when they're ready  ──>  actions/status  ────────┘
```

A **deploy token** lets the CI do this and nothing else:

- It uploads releases, only of images signed with a key registered on the server, and deletes old ones it uploaded itself.
- It starts, pauses, resumes and ends rollouts, only to the cohorts it names. It can't reach every device.
- It reads releases and rollouts, with each device's outcome.
- It can't read devices, crashes or logs, register keys, or make other tokens.
- It belongs to the project rather than to a person, always expires, and is in the audit log under its own name.

An administrator makes one on the server, under **Updates**, **Deploy tokens**.

## Keys: one for the bench, one for your products

CI has to sign each build, so its signing key sits in the CI's secrets. Keep that key away from your products:

- **The bench key.** Build the test devices' bootloader with a key of their own, and give CI its private half. Register its
  public half on the server under **Signing keys**.
- **The product key.** Keep it offline, as [Before you ship](README.md#before-you-ship) says. Sign product releases with it
  yourself, or in a CI job that runs only after a person approves it, such as a GitHub environment with required reviewers.

Then a build that leaks out of CI, or a token used for the wrong cohort, can't run on a product: its bootloader refuses
any image the product key didn't sign. A deploy token's cohorts are a second guard, not the only one.

The server takes images signed with any key registered in the project, so registering the bench key doesn't let anyone
sign products with it. Each device checks the signature against the key in its own bootloader, as always.

## Setting it up

On the server, once:

1. **Put the test devices in a cohort**, such as `test-bench`, on each device's page under **Settings**.
2. **Register the bench key's public half** under **Updates**, **Signing keys**. Get it with
   `imgtool getpub -k bench-signing-key.pem -e pem`.
3. **Make a deploy token** under **Updates**, **Deploy tokens**, for the cohort `test-bench`. Copy the token: it's shown once.

In your firmware's repository on GitHub, under **Settings**, **Secrets and variables**, **Actions**:

| Name | Kind | Value |
|---|---|---|
| `TRACEGALE_DEPLOY_TOKEN` | Secret | The deploy token |
| `MCUBOOT_SIGNING_KEY` | Secret | The bench key's private half, in PEM form |
| `TRACEGALE_SERVER` | Variable | The address CI reaches the server's admin side at, such as `https://fleet.example.com:8444` |
| `TRACEGALE_SERVER_CA` | Variable | Only if that address uses the server's own certificate: the contents of `server-ca.pem`, which the web app offers under **Updates**, **From a build machine**. It isn't secret |

Then add the workflow, as the next section says.

**Can CI reach the server?** GitHub's own runners are on the internet, so the server's admin side must be reachable from
there, such as through a reverse proxy with a public certificate. If it isn't, run the job on a
[self-hosted runner](https://docs.github.com/en/actions/hosting-your-own-runners) inside your network, which is usual for a
hardware-in-the-loop bench anyway.

## The workflow

[`actions/examples/tracegale-deploy.yml`](../../actions/examples/tracegale-deploy.yml), step by step:

1. **Check out** the repository into `firmware/`.
2. **Set up the workspace** with `zephyrproject-rtos/action-zephyr-setup`, which reads your `west.yml`, fetches the modules,
   Tracegale among them, and installs the Zephyr SDK.
3. **Write the signing key** from its secret to a file only the job can read.
4. **Build** with sysbuild and that key: `-DSB_CONFIG_BOOT_SIGNATURE_KEY_FILE=...`. The step then checks that
   `CONFIG_TRACEGALE_OTA=y`, since Tracegale turns updates off in a build that uses MCUboot's development key.
5. **Remove the key**, whatever happened before.
6. **Deploy** with `actions/deploy`: the image is `build/<app>/zephyr/zephyr.signed.bin`.
7. **Keep the build** as an artifact: the signed image, and the ELF for decoding crashes.

A commented-out job at the end shows where your bench tests go, with `actions/status` after them.

### `actions/deploy`

| Input | | |
|---|---|---|
| `server` | Required | The admin address, such as `https://fleet.example.com:8444` |
| `token` | Required | The deploy token, from a secret |
| `server-ca` | | The server's certificate authority in PEM form, if the address doesn't use a public certificate |
| `image` | Required | The signed image, `build/<app>/zephyr/zephyr.signed.bin` |
| `hardware` | Required | The hardware name the devices report: `CONFIG_TRACEGALE_HARDWARE`, the board target unless you set it |
| `cohort` | | The cohort to roll it out to. Empty uploads only |
| `percent` | | How much of the cohort, `100` by default |
| `note` | | Shown with the release; the repository and commit by default |
| `replace` | | `true` by default: earlier rollouts of the same hardware to the cohort end, so the devices get only the newest build |
| `keep` | | `5` by default: the token's newest 5 releases for the hardware stay, and older ones no rollout uses are deleted, so CI doesn't fill the project's image quota. `0` keeps all |

Outputs: `release-id`, `version`, `rollout-id` and `rollout-url`.

### `actions/status`

| Input | | |
|---|---|---|
| `server`, `token`, `server-ca` | | As for `deploy`. An account's API token works too |
| `rollout-id` | Required | From `deploy`'s `rollout-id` |
| `json` | | A file for the whole answer, with every device: `tracegale-rollout.json` by default |

Outputs: `state` (running, paused or ended), and the counts `installed`, `offered` (still downloading or about to), `failed`
and `reached`. Each device in the JSON file has its `state`, `downloaded` bytes, `size`, `failures` and `last_outcome_name`,
the reason a try failed, as in [Errors](errors.md).

### Without GitHub Actions

Any CI runs the script the same way. The token comes from the environment, never the command line:

```
export TRACEGALE_DEPLOY_TOKEN=...        # from your CI's secret store
export TRACEGALE_SERVER_CA="$(cat server-ca.pem)"   # only for the server's own certificate
python3 actions/tracegale_deploy.py --server https://fleet.example.com:8444 deploy \
  --image build/app/zephyr/zephyr.signed.bin --hardware my-board --cohort test-bench
python3 actions/tracegale_deploy.py --server https://fleet.example.com:8444 status --rollout 12 --json rollout.json
```

It prints what it did, and exits with 1 and the server's reason when something is refused.

## What to know

- **Running a job again** changes nothing: the same image is the same release, and a running rollout of it to the cohort is
  left as it is.
- **Versions.** A device refuses an image older than the one it runs, and takes one of the same version with other contents.
  So CI builds of the same `VERSION` reach the bench one after another. Don't let CI's builds have a higher version than your
  next product release, or the bench refuses that release later.
- **A device takes the newest rollout that reaches it.** With `replace`, the older ones also end, so the rollout list stays
  short.
- **Two builds at once:** the example's `concurrency` setting cancels the older one. Otherwise the last rollout to start
  wins.
- **The token expires**, after 30 to 365 days as chosen. The step then fails with "revoked or expired"; make a new token and
  replace the secret. The list of deploy tokens shows how long each has left.
- **If the token leaks,** revoke it under **Deploy tokens**. It stops at once. The rollouts it started keep running until you
  end them.

## Porting the workflow to your firmware

For a person, or an AI agent asked to "add Tracegale deploys to our CI". Do each step, in order, and don't guess a value
that the repository can tell you.

1. **Find how the firmware builds today.** Read `.github/workflows/`, `west.yml`, and any build scripts. Note the board
   target, the application's folder, whether the build uses sysbuild, and what sets up the toolchain. If a workflow already
   builds the firmware, add the deploy step to it after the build, rather than adding a second build.
2. **Check that Tracegale's updates can work.** The application needs `CONFIG_TRACEGALE=y` and MCUboot through sysbuild
   (`SB_CONFIG_BOOTLOADER_MCUBOOT=y` in `sysbuild.conf`). See [Over-the-air updates](README.md#over-the-air-updates). If
   updates aren't set up, stop and say so: that's a change to the firmware, not to CI.
3. **Find the hardware name.** It's `CONFIG_TRACEGALE_HARDWARE` if the application sets it, in `prj.conf`, an overlay or a
   board's `.conf` file; otherwise it's the board target, such as `nrf52840dk/nrf52840`. The server's device page shows the
   same name under **Hardware**. A wrong name uploads fine and reaches no device.
4. **Find where the signed image lands.** With sysbuild it's `build/<application folder name>/zephyr/zephyr.signed.bin`.
   With the nRF Connect SDK it's the same file; `dfu_application.zip` holds a copy. Without sysbuild it's
   `build/zephyr/zephyr.signed.bin`.
5. **Copy [`actions/examples/tracegale-deploy.yml`](../../actions/examples/tracegale-deploy.yml)** to
   `.github/workflows/`, and change each line marked `CHANGE`: the board, the application folder, the hardware name, the
   cohort and the toolchain. Pin `actions/deploy` to the Tracegale tag the firmware builds with, the `revision` in
   `west.yml`.
6. **Keep the repository's own way of building** where it differs: a container, a self-hosted runner, a different checkout
   path, or a submodule rather than west. Only the signing key and the deploy step have to be added.
7. **Never put a secret in a file.** The token and the private key go in the repository's secrets, read through
   `${{ secrets.NAME }}`. Don't write them into the workflow, a `.conf` file or a commit, and don't pass the token on a
   command line.
8. **Never sign CI's builds with the product key, or with MCUboot's development key.** Use the bench key.
9. **List what a person must do on the server and in GitHub**, as [Setting it up](#setting-it-up) says: the cohort, the
   bench key's bootloader on the test devices, the registered public key, the deploy token, and the secrets and variables.
   An agent can't do these, and shouldn't be given the token.
10. **Check the workflow file** before committing: valid YAML, every `CHANGE` line changed, and the paths matching what step
    1 found. Then push, and read the job's log: the deploy step prints the release, the rollout and how many devices match.
    "No device reports the hardware" means step 3's name or the cohort is wrong.
