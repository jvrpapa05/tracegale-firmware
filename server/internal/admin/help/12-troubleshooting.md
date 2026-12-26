# When something goes wrong
<!-- order: 14 -->
<!-- icon: lucide/life-buoy -->
<!-- summary: What common problems mean, and what to do. -->

## A device doesn't come online

Run `tracegale status` on the device, and look up its `last error`:

| Error | Meaning | What to check |
|---|---|---|
| 1 | No credentials | Paste all the commands from **Add a device**, ending with `tracegale commit` |
| 2 | Name not found | The server's name, and the application's DNS |
| 3 | No connection | The network, any firewall, and the port: 8443 for HTTPS, 8883 for MQTT |
| 4 | TLS failed | The device must use a name in `TRACEGALE_SERVER_NAMES`, and credentials from this server |
| 9 | The server refused it | Detail 11: the device was revoked or deleted, or its serial number is blocked. After a restore: it was added since the backup, so take it back under **Server**, **Unknown devices** |
| 11 | Storage failed | The application's settings storage. On the nRF91 series, the device's log says whether the modem couldn't go offline or refused |
| 12 | Credentials refused | A piece is missing or doubled, or the key is another device's. Paste all the commands again |
| 13 | The MQTT broker refused it | Detail 5: the certificate isn't from this server |
| 14 | The certificate names no device | Use the certificate this server made for the device |
| 15 | Waiting for approval | Approve it under **Devices**, **To approve** |

All the codes are in [Firmware error codes](https://jvrpapa05.github.io/tracegale-firmware/errors/).

## A device doesn't update

Open the rollout from **Updates**, and look for the device.

| What you see | What to do |
|---|---|
| "No device matches" | The release's hardware name must be exactly the **Hardware** on the device's page |
| The device isn't listed | Wait for its check-in, check its cohort, or raise the percentage |
| The rollout is **Paused** or **Ended** | Resume it, or start another |
| **Offered** for a long time | It may be waiting for the application to let it restart. `tracegale status` shows `update:` |
| **Trying again** or **Failed** | Look up the **Last result** in [Update your devices](07-updates.md) |
| Its firmware has no updates | The build warned, and said why. It needs MCUboot with two slots, your own signing key, and settings storage |

## Every device crashes after an update

Do as [When a release turns out bad](07-updates.md#when-a-release-turns-out-bad) says. Devices that keep crashing take the new build in the
time between two crashes, a bit further each time, so you don't have to catch them online.

A device that crashes before it has a network can't be reached. Your firmware can prepare for that:
[A way out of a crash loop](https://jvrpapa05.github.io/tracegale-firmware/reference/firmware/crash-reports/#a-way-out-of-a-crash-loop).

## An upload is refused

| The server says | What to do |
|---|---|
| Signed with a development key | Build with [your own signing key](07-updates.md) |
| Not signed with a registered key | Sign with the registered key, or register this one under **Updates**, **Keys and tokens** |
| Not an MCUboot image | Upload `zephyr.signed.bin`, not `zephyr.bin` or the ELF file |

## A crash isn't decoded

Open it from **Can't be read yet** on the **Issues** page, which says what it needs. Usually its build's [ELF file](05-symbol-files.md) is missing.

## You can't log in

| What you see | What to do |
|---|---|
| "That username and password don't match" | Check both. After 10 wrong tries, the account waits 15 minutes |
| **Too many attempts** | Wait a minute: your address tried more than 10 times |
| **Change your password** | Your password was temporary. Choose your own |
| You forgot your password | See "Passwords" in [Manage members and projects](10-accounts.md) |

![The page shown after too many login attempts.](images/too-many-attempts.png)

## Something else

The server's log has the device and the message ID for everything a device sent:

```sh
docker compose logs server
```

`tracegale status` shows the same ID as `last message`.
