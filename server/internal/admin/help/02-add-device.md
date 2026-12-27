# Add devices
<!-- order: 2 -->
<!-- icon: lucide/key-round -->
<!-- summary: Let devices add themselves with an enrollment key, or give one device its credentials by hand. -->

Every device has its own certificate and private key, so a lost device puts only itself at risk.

| | Enrollment key | By hand |
|---|---|---|
| **Best for** | Any number of devices, and production | One device, or the nRF91 series' modem |
| **Work for each device** | None, or one short command | A page of shell commands |
| **Private key** | Made on the device, and never leaves it | Made by the server, and pasted into the device |

## Enroll devices

1. Open **Devices**, then **Enrollment keys**.

![The Devices page. Enrollment keys is at the top right.](images/devices-enroll.png)

2. Choose **New key**, and give it a name, such as a product or a batch.
3. Choose what happens to new devices:
   - They **are added at once**, if you keep the firmware images to yourself.
   - They **wait for approval**, if other people can get the images.

![A new enrollment key, and what happens to the devices it adds.](images/enroll-key-new.png)

4. Choose **Create key**. Copy the **token**, and download the **build file**, `tracegale.conf`.

![The new key. The token is shown only this once; the build file can be downloaded again from the key's page.](images/enroll-key-created.png)

5. Put `tracegale.conf` next to your `prj.conf` and commit it. It holds no secret.
6. Build, and give the devices the token one of these ways:

<!-- tabs -->

#### Built into the firmware

Nothing to do on each device. Keep `tracegale-token.conf` out of your repository.

```sh
echo 'CONFIG_TRACEGALE_ENROLL_TOKEN="tge_..."' > tracegale-token.conf
west build -b <board> <app> -- -DEXTRA_CONF_FILE="tracegale.conf;tracegale-token.conf"
```

#### Typed into each device

The firmware image holds no secret.

```sh
west build -b <board> <app> -- -DEXTRA_CONF_FILE=tracegale.conf
```

Then once, in each device's shell:

```console
uart:~$ tracegale enroll tge_...
enrolling
```

<!-- /tabs -->

7. Turn the devices on.

> [!TIP]
> **It worked if:** each device appears under **Devices**, named after its serial number. `tracegale status` shows that number too.

> [!WARNING]
> **Keep the token secret.** Anyone who has it can add devices to this project, and nothing else. If it leaks, revoke the key on its page and make another. Devices it enrolled keep working. Once it's revoked, an administrator can delete it from the same page, to take it off the list.

### Approve a device

Open **Devices**, then **To approve**, and open the device.

![A device waiting for approval, with its serial number and when it asked.](images/device-waiting.png)

| You see | Choose |
|---|---|
| A new device that's yours | **Approve**. It gets its certificate within a minute or so |
| A new device you don't recognise | **Decline and revoke**. It can't ask again, even once it's deleted |
| A known device asking with a new key, after an erase or a reflash | **Approve**, but only if you know why it lost its key. Otherwise **Decline the new key** |

> [!TIP]
> **Does a firmware upload erase the device's key?** While you're testing, an administrator can open its **Settings** and choose **Accept for 8 hours**. It then gets new keys without approval. Updates sent through Tracegale don't erase the key. Meanwhile, someone with your enrollment token and the device's serial number could pose as it.
> Every other device still waits.

## Add one device by hand

1. Open **Devices**, then **Add a device**.
2. Give it a name you'll recognise. Under **Connects over**, choose **HTTPS**, or **MQTT** if its firmware has `CONFIG_TRACEGALE_TRANSPORT_MQTT=y`. Choose **Create device**.

![Naming the new device.](images/device-new.png)

3. Copy the commands it shows.

![The new device's commands. Copy them now: the private key is shown only this once.](images/device-created.png)

4. Build the firmware with `CONFIG_TRACEGALE_SHELL_PROVISION=y`, and open the device's shell.
5. Paste the commands, ending with `tracegale commit`.
6. Choose **Watch it come online**.

> [!TIP]
> **It worked if:** the device changes to **Online**.

![The device list: each device's last 24 hours on one line, those in trouble first.](images/devices-list.png)

> [!WARNING]
> **Copy the commands now.** They hold the private key, and the server doesn't keep it. If you lose them, revoke the device and add it again.

<details>
<summary>What if a line is pasted twice?</summary>

Each `tracegale cred` line reports its total so far, and the page says what each total should end at. If one is larger, paste all the commands again: they start by clearing. `tracegale commit` refuses credentials that are incomplete, doubled, or don't belong together.

</details>

## Remove a device

1. Open the device, then **Settings**, and choose **Revoke device…**. The server refuses it from its next message.
2. To remove it for good, an administrator opens it under **Revoked** and chooses **Delete device…**.

![Deleting a revoked device, with the choice to let it enroll again.](images/device-delete.png)

> [!CAUTION]
> **Deleting can't be undone.** The device's record, crashes and update history go at once. Its logs and metrics can't be opened any more, and leave the server when their time is up.

### Reuse the board

A deleted device that enrolled stays blocked, so a stolen one can't come back as new. To use the board again:

1. Tick **Allow this device to enroll again** when you delete it. Or later, choose **Allow again** under **Enrollment**, **Blocked**.
2. Erase the board's flash. Or run `tracegale erase` in its shell, if the build has `CONFIG_TRACEGALE_SHELL_PROVISION=y`.

![Blocked devices, on the Enrollment keys page.](images/enroll-blocked.png)

> [!WARNING]
> **Stolen device with the token built in?** Revoke the enrollment key too. The block goes by the serial number a device reports, and someone with the token could report another.

Next: [Add Tracegale to your firmware](03-firmware.md).
