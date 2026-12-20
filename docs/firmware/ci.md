# Deploying from CI
<!-- icon: lucide/git-branch -->
<!-- summary: Let CI upload each build and roll it out to your test devices. -->

Your CI can upload each build to Tracegale and roll it out to test devices, such as a hardware-in-the-loop bench, with nothing copied
by hand.

```mermaid
flowchart LR
    P[Push to main] --> B["CI builds, and signs<br/>with the bench key"]
    B --> D["actions/deploy"]
    D --> S[Tracegale server]
    S --> V["Test devices<br/>download and install"]
    V -- results --> S
    T["Your bench tests"] --> A["actions/status"] --> S
```

| | What it does |
|---|---|
| [`actions/deploy`](../../actions/deploy/action.yml) | Uploads a signed image and starts a rollout to one cohort, which replaces the previous build's. Finishes once the rollout has started. |
| [`actions/status`](../../actions/status/action.yml) | Reports what each device in a rollout did: installed, still downloading, or failed and why. |
| [`actions/examples/tracegale-deploy.yml`](../../actions/examples/tracegale-deploy.yml) | A workflow that builds, signs and deploys on every push to `main`. Copy it into your firmware's repository. |

Both run [`actions/tracegale_deploy.py`](../../actions/tracegale_deploy.py), which needs only Python 3.8, so any other CI can run it too.

> [!IMPORTANT]
> **Neither action waits for the devices.** Your own tests decide what a pass is: a test of a bad image passes when the device refuses
> it. The status action only reports.

## Keys: one for the bench, one for your products

CI signs each build, so its key sits in the CI's secrets. Keep that key away from your products:

| | Bench key | Product key |
|---|---|---|
| **Where it's kept** | The CI's secrets | Offline, as [Before you ship](README.md#before-you-ship) says |
| **What trusts it** | The test devices' bootloader | Your products' bootloader |
| **Who signs** | CI, for every push | You, or a CI job that a person approves |

A build that leaks from CI then can't run on a product, whose bootloader refuses it. Registering the bench key on the server changes
nothing about that.

## Setting it up

On the server, once:

1. **Put the test devices in a cohort**, such as `test-bench`, on each device's page under **Settings**.
2. **Register the bench key's public half** under **Updates**, **Keys and tokens**:

```sh
imgtool getpub -k bench-signing-key.pem -e pem
```

3. **Make a deploy token** for that cohort, as an administrator, under **Updates**, **Keys and tokens**. Tick the cohort: the form lists only
   cohorts a device has, so do step 1 first. It's shown once.

In your firmware's repository on GitHub, under **Settings**, **Secrets and variables**, **Actions**:

| Name | Kind | Value |
|---|---|---|
| `TRACEGALE_DEPLOY_TOKEN` | Secret | The deploy token |
| `MCUBOOT_SIGNING_KEY` | Secret | The bench key's private half, in PEM form |
| `TRACEGALE_SERVER` | Variable | The address CI reaches the server's admin side at, such as `https://fleet.example.com:8444`. Any address that reaches the admin API will do, such as port 443 of a public name behind a reverse proxy |
| `TRACEGALE_SERVER_CA` | Variable | Only if that address uses the server's own certificate: the contents of `server-ca.pem`, which the web app offers under **Updates**, **Upload a release**, **From a build machine**. It isn't secret |

> [!WARNING]
> **Can CI reach the server?** GitHub's own runners come from the internet, so the admin side must be reachable from there, such as through
> a reverse proxy. If it isn't, use a [self-hosted runner](https://docs.github.com/en/actions/hosting-your-own-runners) inside your
> network.
>
> **Is there a login gate in front of it?** A gate such as Pangolin, Cloudflare Access or Authelia answers CI with its own sign-in page.
> The script then stops with "the server answered with a web page". Let requests that carry an `Authorization` header through to the
> admin API, or use a self-hosted runner inside the gate.

## If the build holds an enrollment token

A build made with an [enrollment key](README.md#enrollment) and a built-in token can enroll as many devices as it's flashed onto.
In CI, treat the token like the signing key, and every image that holds it like a secret:

- **Keep the token in a secret,** or a file on a self-hosted runner, and write `tracegale-token.conf` only for the job: `umask 077`
  before writing it, and remove it in a step with `if: always()`.
- **Keep the images for days, not months:** `retention-days` on `actions/upload-artifact`, and never a public release.
- **Choose "wait for approval"** when you make the key, so a copy of an image that leaks enrolls nothing until someone approves it.
- **If an image leaks,** revoke its enrollment key under **Devices**, **Enrollment keys**. Devices that already enrolled keep working.

The images CI deploys to devices already in the field don't need a token: those devices have their own certificates.

## The workflow

Copy [`actions/examples/tracegale-deploy.yml`](../../actions/examples/tracegale-deploy.yml) into `.github/workflows/`, and change each
line marked `CHANGE`.

<details>
<summary>What does each step do?</summary>

1. **Check out** the repository into `firmware/`.
2. **Set up the workspace** with `zephyrproject-rtos/action-zephyr-setup`, which reads your `west.yml` and installs the Zephyr SDK.
3. **Write the signing key** from its secret to a file only the job can read.
4. **Build** with sysbuild and that key, then check that `CONFIG_TRACEGALE_OTA=y`, since updates are off with MCUboot's development key.
5. **Remove the key**, whatever happened before.
6. **Deploy** `build/<app>/zephyr/zephyr.signed.bin` with `actions/deploy`.
7. **Keep the build** as an artifact: the signed image, and the ELF for decoding crashes.

A commented-out job at the end shows where your bench tests go, with `actions/status` after them.

</details>

### `actions/deploy`

| Input | Needed | Meaning |
|---|---|---|
| `server` | Required | The admin address, such as `https://fleet.example.com:8444` |
| `token` | Required | The deploy token, from a secret |
| `server-ca` | | The server's certificate authority in PEM form, if the address doesn't use a public certificate |
| `image` | Required | The signed image, `build/<app>/zephyr/zephyr.signed.bin` |
| `elf` | | The build's ELF file, `build/<app>/zephyr/zephyr.elf`, uploaded first so the server decodes this build's crashes. Needs a server of 1.0.0-rc.13 or later |
| `hardware` | Required | The hardware name the devices report: `CONFIG_TRACEGALE_HARDWARE`, the board target unless you set it |
| `cohort` | | The cohort to roll it out to. Empty uploads only |
| `percent` | | How much of the cohort, `100` by default |
| `pause-after-failures` | | Pause the rollout once this many devices fail its update; `0`, the default, never |
| `note` | | Shown with the release; the repository and commit by default |
| `replace` | | `true` by default: earlier rollouts of the same hardware to the cohort end, so the devices get only the newest build |
| `keep` | | `5` by default: the token's newest 5 releases for the hardware stay, and older ones no rollout uses are deleted, so CI doesn't fill the project's image quota. `0` keeps all |

Outputs: `release-id`, `version`, `rollout-id` and `rollout-url`.

### `actions/status`

| Input | Needed | Meaning |
|---|---|---|
| `server`, `token`, `server-ca` | | As for `deploy`. An account's API token works too |
| `rollout-id` | Required | From `deploy`'s `rollout-id` |
| `json` | | A file for the whole answer, with every device: `tracegale-rollout.json` by default |

Outputs: `state` (running, paused or ended), and the counts `installed`, `offered` (still downloading or about to), `failed` and
`reached`. In the JSON file, each device has its `state`, `downloaded` bytes, `size`, `failures` and `last_outcome_name`, the reason a
try failed, as in [Errors](errors.md).

### Without GitHub Actions

Any CI can run the script. The token comes from the environment, never the command line:

```sh
export TRACEGALE_DEPLOY_TOKEN=...        # from your CI's secret store
export TRACEGALE_SERVER_CA="$(cat server-ca.pem)"   # only for the server's own certificate
python3 actions/tracegale_deploy.py --server https://fleet.example.com:8444 deploy \
  --image build/app/zephyr/zephyr.signed.bin --elf build/app/zephyr/zephyr.elf --hardware my-board --cohort test-bench
python3 actions/tracegale_deploy.py --server https://fleet.example.com:8444 status --rollout 12 --json rollout.json
```

It prints what it did, and exits with 1 and the server's reason when something is refused.

## What a deploy token can do

| It can | It can't |
|---|---|
| Upload images signed with a registered key, and delete old ones it uploaded | Register keys |
| Upload symbol files, so its builds' crashes are decoded. An upload never replaces a file already there | List or delete symbol files |
| Start, pause, resume and end rollouts to the cohorts it names | Reach any other device |
| Read releases and rollouts, with each device's outcome | Read devices, crashes or logs |
| | Make other tokens |

It belongs to the project rather than a person, always expires, and is in the audit log under its own name. What it uploads and starts
shows on **Updates** and **Symbol files** with a `CI` tag and its name, beside `Web` for the web app and `API` for an account's token.

## What to know

| If | Then |
|---|---|
| **A job runs again** | Nothing changes: the same image is the same release, and its rollout is left as it is |
| **CI builds share a `VERSION`** | They still reach the bench, one after another. Don't let CI's version pass your next product release, or the bench refuses that release |
| **Two builds run at once** | The example's `concurrency` setting cancels the older. Otherwise the last rollout to start wins |
| **The token expires** | The step fails with "revoked or expired". Make a new one and replace the secret. The list of tokens shows how long each has left |
| **The token leaks** | Revoke it under **Updates**, **Keys and tokens**, which stops it at once. End the rollouts it started yourself |
| **The server isn't set up yet** | The example skips the deploy until the `TRACEGALE_SERVER` variable exists, so builds stay green in the meantime, and in forks |
| **You'd rather not deploy every push** | Deploy only versions that are new. Release each new `VERSION` once, for example as a GitHub release that's never replaced, and start the deploy job only when a release was made, plus by hand (`workflow_dispatch`) to send the same version again. The ELF file then always matches what devices run. Run again, a device that already has it reports it installed, which tests the whole chain |

## Porting the workflow to your firmware

For a person, or an AI agent asked to "add Tracegale deploys to our CI". Do each step, in order, and don't guess a value that the
repository can tell you.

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
   `west.yml`. With Tracegale as a git submodule instead, use the actions from it, such as
   `uses: ./modules/tracegale/actions/deploy`: they then always match the firmware's version.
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
