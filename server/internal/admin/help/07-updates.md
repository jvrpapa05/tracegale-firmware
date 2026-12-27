# Update your devices
<!-- order: 7 -->
<!-- icon: lucide/refresh-cw -->
<!-- summary: Send signed firmware to devices a few at a time, and stop when something goes wrong. -->

<!-- include-site: diagrams/update.md -->

- **Only firmware you signed runs.** The device's bootloader checks, and the server never has your key.
- **A bad image goes back.** If new firmware can't reach the server, the bootloader brings the old one back.
- **You choose who gets it, and how fast.** Start with a few devices, then widen.

## Once: your signing key

Your firmware needs MCUboot with two image slots, as [Add Tracegale to your firmware](03-firmware.md) sets up, and a key of your own.

1. Make the key, on a machine you trust:

```sh
imgtool keygen -k signing-key.pem -t ecdsa-p256
```

2. Name it in your application's `sysbuild.conf`, then build and flash your devices:

```ini
SB_CONFIG_BOOT_SIGNATURE_KEY_FILE="/path/to/signing-key.pem"
```

3. Print its **public** half:

```sh
imgtool getpub -k signing-key.pem -e pem
```

4. In **Updates**, **Keys and tokens**, choose **Manage** beside **Signing keys**. Enter a name, paste the public half, and choose **Register key**. The server then refuses any image you didn't sign.

![Signing keys. The public half goes in the outlined box.](images/signing-keys.png)

> [!CAUTION]
> **Back up `signing-key.pem`, and keep it off the server.** If you lose it, devices in the field can never be updated. If someone else gets it, they can sign firmware for them.

> Images signed with MCUboot's development keys are always refused, because anyone can sign with those. A build that names no key uses one, and warns.

## Upload a release

1. **Raise the version** in your application's `VERSION` file, and build. Devices refuse a version older than the one they run.
2. On **Updates**, choose **Upload a release**, and pick the signed image:

| Build | File |
|---|---|
| With sysbuild | `build/<application>/zephyr/zephyr.signed.bin` |
| Without sysbuild | `build/zephyr/zephyr.signed.bin` |
| Encrypted images | `zephyr.signed.encrypted.bin`, in the same folder |

3. As **Symbol file**, pick the same build's `zephyr.elf`, so that its crashes can be read. If it's of another build, the page says so. You can also add it later, under **Symbols**.
4. Choose the **Hardware**, which must be exactly what your devices report, then **Upload**.

![Uploading a release, with the hardware outlined.](images/updates-upload.png)

<details>
<summary>My hardware isn't in the list?</summary>

The list has the names your devices have reported. For devices that haven't connected yet, choose **Another name** and type it. Each device's page shows its name as **Hardware**.

</details>

## Put test devices in a cohort

A cohort is a named group of devices, such as `beta`. Open a device, then **Settings**. Enter a name under **Cohort**, and choose **Change**.

![A device's page. Its cohort is set in the outlined box.](images/device-cohort.png)

On **Devices**, choose a cohort to list only its devices, with how many are online: a quick way to check that a rollout will reach
the ones you mean.

## Start a rollout

1. On **Updates**, choose **Roll out** beside the release that you uploaded. For an older one, choose **Start a rollout**, then the release.
2. Enter a **cohort**, or leave it empty for every device.
3. Enter a **percentage**, or leave it at 100.
4. Leave **End earlier rollouts to the same devices** ticked, so the devices are offered only this release, then choose **Start rollout**.

![Starting a rollout: the release, who gets it, and how many of them.](images/rollout-new.png)

Each device gets the update at its next check-in. An interrupted download goes on from where it stopped.

> [!TIP]
> **A sensible order:** the test cohort at 100%, then every device at 10%, then more as the results come in.

<details>
<summary>It says that no device matches?</summary>

No device in that cohort has reported the release's hardware. The form lists the cohorts that have it. Change the cohort, or choose **Start anyway** if the devices haven't checked in yet.

![A rollout that would reach no device: the form says so, and lists the cohorts with that hardware.](images/rollout-no-match.png)

</details>

## Watch it

**Updates** lists the rollouts under way, each with its progress: dark for installed, teal for under way, orange for failed. **Started** and **Uploaded** say who did it, and how:

| Tag | Means |
|---|---|
| `Web` | Someone used the web app |
| `API` | A script, with that person's API token |
| `CI` | A build pipeline, with the deploy token it's named after |

<details>
<summary>A rollout says Overtaken?</summary>

A newer rollout of the same hardware to the same cohort is at 100%. A device is always offered the newest rollout that matches it, so the older one can't reach any device. The button above the list ends all of these at once, to tidy it. Nothing changes for the devices. One that every device had installed before stays under **Complete**.

A script avoids them with `"replace": true` when it starts a rollout.

</details>

![A rollout's progress. One device has failed: the line shows when.](images/rollout.png)

![The devices of a rollout, with their status and last result.](images/rollout-devices.png)

The time under **Updated** opens that device's progress in this rollout.

| Status | Meaning |
|---|---|
| **Offered** | It knows about the update, and hasn't started downloading |
| **Downloading, 40%** | Slow links take minutes: about 1 to 2 KB a second over cellular or MQTT |
| **Downloaded** | It has the whole image, and is waiting to restart |
| **Trying again** | A try failed, and it's offered the image again |
| **Installed** | It runs the new firmware, and has reached the server with it |
| **Failed** | It failed three times, or can't succeed. It isn't offered this rollout again |

### If a device fails

| Last result | What to do |
|---|---|
| The bootloader didn't start it | Sign with the key that the device's bootloader was built with. If the image is encrypted, the bootloader also needs the key for that |
| Signed with another key | Sign with the key that the device's bootloader was built with |
| It can't decrypt the image | The signature is fine. Encrypt it for the key in the device's bootloader, or upload it without encryption |
| Started, then went back to the old firmware | It didn't reach the server in time, or restarted. Try it on your bench, and look under **Issues** |
| The download was damaged | Nothing. It's downloaded again |
| Too large for the device | Make the image smaller, or check the hardware name |
| Not an MCUboot image | Upload the signed image that your build makes, such as `zephyr.signed.bin`. An encrypted image needs `CONFIG_TRACEGALE_OTA_ENCRYPTED=y` in the firmware, from 1.0.0-rc.7 |
| Refused as older than what it runs | Raise the version, and upload again |
| The device's storage failed | Check the device's flash |

## Pause, change or end a rollout

| Choose | What happens |
|---|---|
| **Pause** | Offers and downloads stop at once. Devices keep what they have, and go on when you resume |
| A percentage under **Reaches**, then **Set** | Raising it only adds devices. Lowering it stops the ones that fall outside |
| **End rollout…** | It stops for good, after you confirm |

![Ending a rollout, and what that does.](images/rollout-abort.png)

### When devices fail it

**Pause after failures**, on the form that starts a rollout, pauses it by itself once that many devices have failed
it for good: the bootloader refused the image, or it failed three times. The form suggests 5; 0 never pauses it. A rollout that
paused itself says so in red at the top of its page, and in the audit log. Look at the failed devices first: **Failed** lists them. **Resume**
allows as many more failures before it pauses again.

### When every device has it

Once every device a rollout reaches runs its version, it's marked **Complete**, and moves under **Complete** on **Updates**.
There's no need to end it: it sends nothing more, and it still updates a device that joins its cohort or comes back online.

### When a release turns out bad

1. **End its rollout,** so that no more devices get it.
2. Fix the fault, **raise the version**, and upload and roll out the new release.

> [!WARNING]
> **Ending a rollout doesn't bring old firmware back.** Devices that installed the release keep it, and one that has downloaded it all may still install it at its next restart.

## From CI

Your CI can upload each build and its ELF file, and roll it out to test devices by itself, with a **deploy token**. The token can only upload releases and symbol files, and roll out to the cohorts it names.

1. Put the test devices in a cohort of their own, such as `test-bench`.
2. Give their bootloader a signing key of their own, and register its public half. Your CI signs with it, and your products' key stays offline.
3. An administrator opens **Updates**, **Keys and tokens**, **Manage** beside **Deploy tokens**, chooses **New token**, and ticks the cohort. Only cohorts a device has are listed.
4. Copy the token into your repository's secrets as `TRACEGALE_DEPLOY_TOKEN`. The page shows the other values, and the step to add to your workflow.

![A new deploy token's page, with the secrets and the workflow step.](images/deploy-token-created.png)

<details>
<summary>What can a deploy token not do?</summary>

It can't reach devices outside its cohorts, read devices, crashes or logs, register keys, or upload an image that no registered key signed. What it does is in the **Audit log** under its name.

It expires, so make a new one in time. If it leaks, revoke it at once, and end the rollouts it started.

</details>

A ready-made GitHub Actions workflow, and how to fit it to your firmware, are in [Deploying from CI](https://jvrpapa05.github.io/tracegale-firmware/ci/). For an IDE or a script of your own, see [Uploading from your own tool](https://jvrpapa05.github.io/tracegale-firmware/upload-tool/).

Next: [Watch your fleet's metrics](08-metrics.md).
