# Add Tracegale to your firmware
<!-- order: 3 -->
<!-- icon: lucide/cpu -->
<!-- summary: Add the module to a Zephyr application, build it, give the device its credentials, and check it connects. -->

One line in `prj.conf` turns Tracegale on. Your application needs no Tracegale code, and keeps its own network connection.

## What you need

| Need | Details |
|---|---|
| **Zephyr** v3.7 LTS, or v4.1 to v4.5 | Or the nRF Connect SDK v2.9 to v3.4 |
| **A network** with TCP | Ethernet, Wi-Fi or cellular, already working in your application |
| **Settings storage** | A flash partition, to keep the credentials across restarts |
| **Random numbers** | A hardware generator, which TLS needs |
| **Memory** | About 117 KB of flash and 34 KB of RAM, plus 12 to 16 KB of heap while connected. Far less if your application already uses TLS |

New to networking on this board? Start with [Port to a new board](04-port-to-a-board.md).

## 1. Add the module

In your workspace's `west.yml`:

```yaml
manifest:
  remotes:
    - name: tracegale
      url-base: https://github.com/jvrpapa05
  projects:
    - name: tracegale-firmware
      remote: tracegale
      revision: main
      path: modules/lib/tracegale
```

Then fetch it:

```sh
west update
```

> [!TIP]
> For a product, set `revision` to a release tag in place of `main`.

## 2. Turn it on

In your application's `prj.conf`:

```ini
CONFIG_TRACEGALE=y
```

That one line starts a thread of Tracegale's own that checks in at start-up and every hour: the quickest way to try it.

> [!TIP]
> **Recommended for products: check in from your own code.** Turn the thread off and call `tracegale_check_in()` where your
> application decides. The check-in is then a line you can see, log, step through in a debugger and time around your own work,
> rather than something that happens on its own thread, out of sight.

```ini
CONFIG_TRACEGALE=y
CONFIG_TRACEGALE_AUTOSTART=n
CONFIG_MAIN_STACK_SIZE=4096
```

```c
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/random/random.h>
#include <tracegale/tracegale.h>

LOG_MODULE_REGISTER(app);

int main(void)
{
	/* Bring up your own network link first. */

	for (;;) {
		int rc = tracegale_check_in(K_SECONDS(120)); /* one attempt: check-in, crashes, metrics, logs, updates */

		if (rc != 0) {
			LOG_WRN("Tracegale check-in failed: %d", rc);
		}
		/* Retry sooner after a failure, with a random spread, so a fleet doesn't reconnect all at once after an outage. */
		k_sleep(rc == 0 ? K_HOURS(1) : K_SECONDS(300 + sys_rand32_get() % 300));
	}
	return 0;
}
```

Each call is one attempt that sends whatever is waiting, and returns 0 or a negative error code, listed in
[When something goes wrong](12-troubleshooting.md). It runs on the calling thread, so give that thread at least 4,096 bytes of
stack on Arm and 6,144 elsewhere. A call that downloads an update can take minutes.

<details>
<summary>What should the rest of prj.conf have?</summary>

Your application's own networking and settings. One that uses Ethernet and keeps settings in flash has lines like these:

```ini
CONFIG_NETWORKING=y
CONFIG_NET_IPV4=y
CONFIG_NET_TCP=y
CONFIG_NET_SOCKETS=y
CONFIG_DNS_RESOLVER=y
CONFIG_FLASH=y
CONFIG_FLASH_MAP=y
CONFIG_NVS=y
CONFIG_SETTINGS=y
CONFIG_SETTINGS_NVS=y
CONFIG_SHELL=y
```

The shell is optional, but it's the easiest way to check on a device. For cellular, the `connect` sample's `overlay-cellular.conf` shows the lines to add.

</details>

<details>
<summary>How do I use MQTT instead of HTTPS?</summary>

Add one more line. Every feature stays the same.

```ini
CONFIG_TRACEGALE_TRANSPORT_MQTT=y
```

The device then uses port **8883** in place of 8443. MQTT takes about as much memory, but some networks block its port.

</details>

<details>
<summary>What's different in the nRF Connect SDK?</summary>

Nothing on most chips: the same line works, updates and enrollment included. On the **nRF91 series**, the modem keeps the credentials and makes the device's key itself. It takes new credentials only while LTE is off, so Tracegale takes LTE offline for a moment for each change, then brings it back. An application that manages LTE itself can define `tracegale_modem_offline()` to do that its own way.

The `connect` sample's `overlay-nrf-modem.conf` shows the lines an application needs.

</details>

## 3. Set a version

Put a file named `VERSION` next to your `CMakeLists.txt`. Without it, devices show their firmware as **unknown**.

```ini
VERSION_MAJOR = 1
VERSION_MINOR = 2
PATCHLEVEL = 0
VERSION_TWEAK = 0
EXTRAVERSION =
```

## 4. Build and flash

```sh
west config build.sysbuild true
west build -b <board> <app>
west flash
```

The first line, needed once in a workspace, adds MCUboot, so that you can update devices over the air later.

> [!IMPORTANT]
> **Upload the ELF file of every build you ship.** Without it, the server can't decode that build's crashes. See [Upload symbol files](05-symbol-files.md).

## 5. Give the device its credentials

<!-- tabs -->

#### Enrollment key

The device gets its own certificate on first boot. Build with the key's file and token, as [Add devices](02-add-device.md) shows.

#### Shell

For one device. The server's **Add a device** page gives you the commands. The build needs `CONFIG_TRACEGALE_SHELL_PROVISION=y`.

```console
uart:~$ tracegale server tracegale.example.com 8443
uart:~$ tracegale cred cert MIIBkzCCATmgAwIBAgIQabCQpNh2QGhxx2d2f7PL5TAKBggqhkjO...
cert: 120 bytes
uart:~$ tracegale commit
provisioned
```

#### Your own code

For example, in a factory programming step. Port 0 means the usual port for HTTPS or MQTT, whichever the firmware uses.

```c
#include <tracegale/tracegale.h>

tracegale_provision_server("tracegale.example.com", 0);
tracegale_provision_credential(TRACEGALE_CREDENTIAL_CA, ca_der, ca_len);
tracegale_provision_credential(TRACEGALE_CREDENTIAL_DEVICE_CERT, cert_der, cert_len);
tracegale_provision_credential(TRACEGALE_CREDENTIAL_DEVICE_KEY, key_der, key_len);
tracegale_provision_commit();
```

<!-- /tabs -->

## 6. Check it works

```console
uart:~$ tracegale status
firmware: 1.2.0
state: idle
server: 10.0.2.2:48359
attempts: 1
successes: 1
last error: 0, detail 0
next attempt: 3600 s
crash waiting: 0 bytes
build id: 370d2c970cfe021fd7aab77ffcf07727f40d45e6
```

> [!TIP]
> **It worked if:** `successes` is 1 or more, and the device is **Online** on the server.

| Line | What it tells you |
|---|---|
| `state` | `idle` between check-ins. `tracegale checkin` checks in now; with Tracegale's own thread, `tracegale connect` does too |
| `last error` | Why the last attempt failed. See [When something goes wrong](12-troubleshooting.md) |
| `build id` | The server needs a symbol file with this ID to decode crashes |

The real output has a few more lines than this.

## 7. Crash reports

They're on by default on Arm Cortex-M and RISC-V. After a crash, the device restarts and sends the report at its next check-in.

> [!WARNING]
> **Turn on `CONFIG_SETTINGS`.** Without it, a crash is lost if the power goes off before it's sent.

<details>
<summary>Which options can I change?</summary>

| Option | Default | Change it when |
|---|---|---|
| `CONFIG_TRACEGALE_CRASH` | `y` | You don't want crash reports |
| `CONFIG_TRACEGALE_CRASH_RAM_SIZE` | `2048` | Crashes arrive marked "cut to fit": raise it. This RAM is used all the time |
| `CONFIG_TRACEGALE_CRASH_KEEP` | `y` with `CONFIG_SETTINGS` | A crash, which holds memory, must never be written to flash |
| `CONFIG_TRACEGALE_CRASH_REBOOT` | `y` | Your application has its own `k_sys_fatal_error_handler()`. Restart from there |
| `CONFIG_TRACEGALE_SHELL_TEST` | `n` | You want to try it all with `tracegale test crash` |

Settings storage needs room for one value of `CONFIG_TRACEGALE_CRASH_RAM_SIZE` + 48 bytes.

</details>

## Before you ship

- [ ] `CONFIG_TRACEGALE_SHELL_TEST` and `CONFIG_TRACEGALE_SHELL_PROVISION` are off, if anyone untrusted can reach the shell
- [ ] The image is signed with your own key. With MCUboot's public development key, updates stay off
- [ ] The chip's readout protection is on, so nobody with a debugger can read the device's key
- [ ] If an enrollment token is built in, and others can get the image, the token's key waits for approval
- [ ] The release build's ELF file is uploaded, and you keep a copy
- [ ] Your existing log lines hold no private data, since logs are sent to the server

Next: [Upload symbol files](05-symbol-files.md).
