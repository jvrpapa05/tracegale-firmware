# Using Tracegale in firmware

Every feature of the firmware module, its options, and what it costs. New to Tracegale? Start with the guide
"Add Tracegale to your firmware", in the web app's Help or on the docs site.

Tracegale uses the connection your application already has, and never turns on networking by itself.

## Setup
<!-- icon: lucide/package-plus -->
<!-- summary: Add the module, and what the one line changes in your build. -->

1. Add Tracegale to your workspace:

<!-- tabs -->

#### West

In your `west.yml`, then run `west update`:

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

For products, pin `revision` to a release tag.

#### Git submodule

When the manifest isn't yours, such as an nRF Connect SDK installed by `nrfutil sdk-manager` or VS Code. Don't edit the SDK's
`west.yml`: a reinstall loses the change.

```sh
git submodule add https://github.com/jvrpapa05/tracegale-firmware modules/tracegale
git -C modules/tracegale checkout <release tag>
west build -b <board> -- -DZEPHYR_EXTRA_MODULES=$PWD/modules/tracegale
```

Or name it once, in your application's `CMakeLists.txt`, before `find_package(Zephyr)`:

```cmake
list(APPEND ZEPHYR_EXTRA_MODULES ${CMAKE_CURRENT_SOURCE_DIR}/modules/tracegale)
```

With that line, sysbuild doesn't see Tracegale. It's enough for everything but MCUboot, which you then set up yourself, with your
[signing key](#before-you-ship).

<!-- /tabs -->

2. Add `CONFIG_TRACEGALE=y` to `prj.conf`.
3. For over-the-air updates, run `west config build.sysbuild true` once, and give the application settings storage.

> [!TIP]
> **For products, run it from your own code.** You then see when it runs, can step through it in a debugger, and time it around your own
> work. The one line alone starts a thread of Tracegale's own, which is the quickest way to try it. See [Running it](#running-it).

That's enough if the application has `CONFIG_NETWORKING` and `CONFIG_NET_TCP`. Without them, the build warns that the device
can't report anything. To move to a newer version, see [Upgrading Tracegale](upgrading.md).

> [!CAUTION]
> **Read your log lines before you turn this on.** Records at info level and above go to the server, where everyone with an
> account can read them. Firmware written before that often logs message texts, phone numbers, or a URL with an access token.
> See [Logs](#logs) for leaving modules or levels out.

### What the one line changes in your build

Each of these is a default, which a line in your `prj.conf` overrides.

| What | Change | To change it |
|---|---|---|
| **Updates** | On when the build has MCUboot and the application has settings storage. The build says whether they're on, or why not | `CONFIG_TRACEGALE_OTA=n` |
| **TLS** | Zephyr's TLS sockets, and the Mbed TLS features the server needs | Your own Mbed TLS options |
| **Crash reports** | On, on Arm Cortex-M and RISC-V. See [Crash reports](#crash-reports) | `CONFIG_TRACEGALE_CRASH=n` |
| **Shell** | A `tracegale` command, if the application has a shell. The ones that change credentials are [off](#provisioning-by-hand) | `CONFIG_TRACEGALE_SHELL=n` |
| **Reset cause** | Read and cleared early in boot. Get it with `tracegale_reset_cause()` | `CONFIG_TRACEGALE_RESET_REASON_CLEAR=n`, and pass your own reading to `tracegale_set_reset_cause()` |
| **Check-ins** | At start-up and every hour, from a thread of Tracegale's own | [Running it from your own loop](#running-it-from-your-own-loop), recommended for products |

<details>
<summary>Where does TLS get its memory?</summary>

From the C library's heap, as without Tracegale. On most boards that's all the RAM left over.

Where that heap is missing or small, Tracegale gives Mbed TLS one of its own, 16 KB (`CONFIG_MBEDTLS_HEAP_SIZE`). That's with the
minimal C library, on boards with an MMU, or in user mode on an MPU that needs power-of-two regions. Zephyr's own default for that
size is 512 bytes, and can win, depending on the order Zephyr reads modules in. The build then stops and says what to set.

If you set that heap yourself, Mbed TLS 3, in Zephyr v3.7 and v4.1 to v4.3, needs about 14,000 bytes for a handshake. The build
warns below that. Mbed TLS 4, from Zephyr v4.4, works in 12,000.

Until 1.0.0-rc.3, Tracegale always turned that heap on, which changed TLS for the rest of the application too.

</details>

### RAM on Wi-Fi chips

On an ESP32 with Wi-Fi, RAM runs short before flash does. Mbed TLS's receive buffer is 16 KB by default. Make it smaller, unless
the application's own TLS connections receive large records:

```ini
CONFIG_MBEDTLS_SSL_IN_CONTENT_LEN=4096
```

That's enough for Tracegale while `CONFIG_TRACEGALE_MAX_MESSAGE` is under about 3.5 KB. A developer confirmed it with MQTT on a
Wi-Fi board. See [What it costs](#what-it-costs), and each board's size in [the board list](boards.md).

## Running it
<!-- icon: lucide/play -->
<!-- summary: From your own loop, one check-in at a time, or on a thread of its own. -->

There are three ways, and each does the same work:

```mermaid
flowchart LR
    L["Your own loop<br/>tracegale_run_engine()"] --> W
    C["One check-in at a time<br/>tracegale_check_in()"] --> W
    T["Tracegale's own thread"] --> W
    W["Check in"] --> X["Crashes"] --> M["Metrics"] --> G["Logs"] --> U["Update"]
```

| Way | When it runs | Best for |
|---|---|---|
| [**Your own loop**](#running-it-from-your-own-loop) | Where your code calls it, in short steps that never wait for the network | Products |
| [**One check-in at a time**](#one-check-in-at-a-time) | Where your code calls it, until the check-in is done | A link that's usually off |
| **Tracegale's own thread** | By itself, with nothing to write | Trying it out. This is what `CONFIG_TRACEGALE=y` alone does |

The first two need `CONFIG_TRACEGALE_AUTOSTART=n`, and work beside each other.

### Running it from your own loop

The recommended way for products. There's no thread of Tracegale's own: your application's loop calls
`tracegale_run_engine()`, which does what is due, in short steps, and returns how many milliseconds to wait before calling it again.
So whatever Tracegale does starts at a line of your code. You see when it runs, can step into it in a debugger, and your own work
goes on in between, during an update too.

```ini
CONFIG_TRACEGALE=y
CONFIG_TRACEGALE_AUTOSTART=n
CONFIG_MAIN_STACK_SIZE=3072
```

```c
#include <zephyr/kernel.h>
#include <tracegale/tracegale.h>

static K_SEM_DEFINE(tracegale_wake, 0, 1);

static void wake_tracegale(void *context)
{
	k_sem_give(context); /* may be called from any thread or an interrupt: only signal here */
}

int main(void)
{
	tracegale_set_wake_handler(wake_tracegale, &tracegale_wake);
	for (;;) {
		uint32_t wait = tracegale_run_engine();

		/* Your own work goes here. */

		k_sem_take(&tracegale_wake, wait == TRACEGALE_ENGINE_IDLE ? K_FOREVER : K_MSEC(wait));
	}
}
```

It keeps the schedule that Tracegale's own thread keeps: a check-in at start-up and every
`CONFIG_TRACEGALE_CHECKIN_INTERVAL_S`, backoff with jitter after failures, and nothing while the link is down. Tracegale calls your
wake handler when it should run sooner: after `tracegale_connect_now()`, when the link comes up, or when new credentials are
provisioned. With `CONFIG_NET_CONNECTION_MANAGER`, add `CONFIG_TRACEGALE_NET_WAKE=y` to be woken when the network comes back after
a failure.

**No call waits for the network.** What a call can take is the longest of these:

| Step | How long |
|---|---|
| A message sent, or a reply read | Encrypting or decrypting about 1 KB: [3 to 5 ms](../reports/2026-12-25-longest-step.md) on a 64 MHz chip |
| Hashing an image or a crash | 4 KB at a time: up to 8 ms there |
| Erasing flash for an update | One page, as long as your chip takes for it: often under 100 ms, and up to 2 s for the largest pages |
| Saving Tracegale's state | A write to settings storage, which now and then erases a page of its own. Keep some of it free: when it's full, Zephyr's NVS erases all of its pages at every try |
| Enrolling, once in a device's life | Making a key pair |

`longest step` in `tracegale status`, or `longest_step_ms` in `tracegale_get_status()`, is the longest on your device since boot.

**Connecting has a thread of its own,** `tracegale_connect`, since looking up the server's name, TCP and the TLS handshake can take
seconds. It runs only while connecting, at the lowest priority, with a stack of `CONFIG_TRACEGALE_CONNECT_STACK_SIZE`. To save
that RAM, set `CONFIG_TRACEGALE_CONNECT_BLOCKING=y`: the call that connects then returns once it has.

### Knowing what happened

Your loop can also read what has happened, for example to drive a light or to write a log of its own. It works with Tracegale's
thread too: your wake handler is then called for each event.

```c
struct tracegale_event event;

while (tracegale_get_event(&event)) {
	switch (event.kind) {
	case TRACEGALE_EVENT_CHECKED_IN:
		led_on();
		break;
	case TRACEGALE_EVENT_FAILED:
		led_blink(event.value); /* a tracegale_error */
		break;
	default:
		break;
	}
}
```

| Event | When | `value` |
|---|---|---|
| `TRACEGALE_EVENT_CHECKED_IN` | The server answered a check-in | |
| `TRACEGALE_EVENT_FAILED` | An attempt failed. Tracegale tries again by itself | The `tracegale_error`; `detail` has the system's error number |
| `TRACEGALE_EVENT_CRASH_SENT` | The server has a crash report | |
| `TRACEGALE_EVENT_UPDATE_READY` | A new image is downloaded and intact, and a restart installs it | |
| `TRACEGALE_EVENT_UPDATE_ENDED` | An update ended, also one that ended while the device restarted | The `tracegale_update_result` |
| `TRACEGALE_EVENT_ENROLLED` | The device has a certificate of its own | |
| `TRACEGALE_EVENT_WAITING_FOR_APPROVAL` | A person has to approve the device in the web app | Seconds until it asks again |

Read late, nothing overflows: each kind keeps its newest, and `missed` counts the ones it replaced. Events are kept from your first call
on, so make one early. An application that never calls it has none of this in its build.

### One check-in at a time

When your application decides for itself when to check in, such as on a link that's usually off, `tracegale_check_in()` makes one
attempt on the calling thread and returns how it went:

```c
int rc = tracegale_check_in(K_SECONDS(120)); /* check-in, crashes, metrics, logs, updates */

if (rc != 0) {
	LOG_WRN("Tracegale check-in failed: %d", rc);
}
```

It has no retry, backoff or schedule of its own. If you call it in a loop, wait a random part longer after a failure, so a fleet
doesn't reconnect all at once after an outage. It works beside `tracegale_run_engine()`, whose schedule then counts from it.

| What to know | Details |
|---|---|
| **Stack** | `tracegale_run_engine()` needs about 2 KB on the calling thread, plus what your own code uses. `tracegale_check_in()` connects there too: allow at least 4,096 bytes on Arm and 6,144 elsewhere |
| **Enrolling** | The first attempt that works only gets the certificate, and `tracegale_check_in()` returns 0 for it too. The next one checks in. To confirm an image yourself, wait for `checkins_answered` in `tracegale_get_status()` to leave 0. It also counts check-ins whose later messages failed |
| **Updates** | `tracegale_check_in()` returns once the download has ended, which can take minutes. `CONFIG_TRACEGALE_OTA_BYTES_PER_CHECK_IN` limits each attempt; `tracegale_update_pause(true)` holds it back altogether |
| **At boot** | Stored state is loaded before `main()` (`CONFIG_TRACEGALE_LOAD_AT_BOOT`, on with updates), so a new image's trial starts at boot. With an update in progress, that hashes the running image once |
| **Shell** | `tracegale connect` asks your loop for an attempt. `tracegale checkin` makes one on the shell's own thread, if `CONFIG_SHELL_STACK_SIZE` is at least 4,096 |
| **`stack free`** | The least that the calling threads had left, or 0 where Zephyr can't measure the thread that's running, as v4.4 on some chips. `kernel thread stacks` shows it then |
| **Your own connection** | A `tg_transport` waits inside its calls, so the engine's calls take as long as it does. [A `tg_link`](#a-connection-that-never-waits) doesn't |

## HTTPS or MQTT
<!-- icon: lucide/arrow-left-right -->
<!-- summary: Choose how devices reach the server, and what each choice costs. -->

HTTPS is the default. For MQTT, add `CONFIG_TRACEGALE_TRANSPORT_MQTT=y`. Every feature and the credentials stay the same.

| | HTTPS | MQTT |
|---|---|---|
| **Option** | `CONFIG_TRACEGALE_TRANSPORT_HTTPS` | `CONFIG_TRACEGALE_TRANSPORT_MQTT` |
| **Server port** | 8443, or 443 behind a proxy | 8883 |
| **Flash** on `nrf52840dk`, Zephyr v4.5 | 119,908 bytes | 120,772 bytes |
| **Firewalls** | Port 443 passes almost everywhere | Some networks block port 8883 |
| **Downloads** | Several pieces at once, so [faster](#how-long-an-update-takes) | The same |
| **Above 50,000 devices** | The server uses all its processor cores, so a fleet is back from an outage sooner | The broker uses one. [How far it goes](../server/scale.md) |

`CONFIG_TRACEGALE_TRANSPORT_NONE` turns reporting off.

> [!WARNING]
> **Each has its own port.** `tracegale server <host>` without a port takes the right one. With the other one's port, the device
> fails with `last error 3`, and `tracegale commit` logs a warning. If your server or proxy uses other ports, set
> `CONFIG_TRACEGALE_SERVER_PORT_HTTPS` or `CONFIG_TRACEGALE_SERVER_PORT_MQTT`.

<details>
<summary>How does it use MQTT?</summary>

MQTT 3.1.1 over TLS, at QoS 1, on a connection of Tracegale's own, apart from any the application has. Each check-in connects, sends
its messages and disconnects. The first message goes out right behind `CONNECT` and `SUBSCRIBE`, without waiting for their answers, so a
check-in takes no longer than over HTTPS. The device's identity is its certificate's common name, so provisioning doesn't change. Messages
use the buffer Tracegale already has.

</details>

### Which MQTT client

| Client | Option | Default when |
|---|---|---|
| Tracegale's own, small | `CONFIG_TRACEGALE_MQTT_CLIENT_OWN` | The application has no MQTT |
| Zephyr's library, shared with the application | `CONFIG_TRACEGALE_MQTT_CLIENT_ZEPHYR` | The application has `CONFIG_MQTT_LIB=y` |

Both pass the same end-to-end checks. Measured on `nrf52840dk`, Zephyr v4.5:

| | Flash | RAM |
|---|---|---|
| Tracegale's own client | 2,410 bytes | 234 bytes |
| Zephyr's library, in an application that already has it | 1,464 bytes | 453 bytes |
| Zephyr's library, in an application that doesn't | 5,380 bytes | 453 bytes |

Zephyr's library waits for the broker twice before the first message. On a link with a round trip of 200 ms, a check-in took 0.7 seconds
with Tracegale's own client, and 1.1 seconds with Zephyr's.

> [!NOTE]
> **Enrolling a whole batch at once over slow cellular links?** Use Tracegale's own client. With Zephyr's, devices that share an
> enrollment key can push each other off the broker while they wait for it. They all get in, but it can take many minutes.

### Behind a proxy that routes by name

It works: the device sends the server's name at the start of TLS (SNI). Give the device a name, not an IP address.

This costs 388 to 404 bytes of flash, for `CONFIG_MBEDTLS_SSL_SERVER_NAME_INDICATION`, or
`CONFIG_MBEDTLS_SERVER_NAME_INDICATION` up to Zephyr v4.3. On the nRF91 series, the modem does it.

## Your own connection
<!-- icon: lucide/cable -->
<!-- summary: Write a transport for a modem that does TLS itself, or a link that's usually off. -->

`CONFIG_TRACEGALE_TRANSPORT_CUSTOM` is for a link Tracegale has no binding for, such as a modem that runs TLS and MQTT itself on
AT commands. Your application provides `tg_transport_get()`, with three functions:

| Function | When it's called |
|---|---|
| `open` | First. If it fails, it cleans up after itself, and `close` isn't called |
| `exchange` | For each message: send it, and return the reply |
| `close` | After every `open` that worked |

All calls come from one thread at a time. The whole contract is in `include/tracegale/transport.h`, a public header that stays
stable between releases. You never need Tracegale's internal source.

### What your transport must do

- **Carry every byte value.** Some modems' MQTT commands accept only UTF-8 unless told otherwise. Look in your modem's
  AT command manual for a setting that turns that check off.
- **Verify the server** against the provisioned CA: its chain, signature and host name. A device without a clock can't check
  expiry; see the header.
- **Read the credentials** in `open` with `tg_store_host()`, `tg_store_port()` and `tg_store_credential()`, in DER form. The
  `tg_cred_*` functions aren't used with a custom transport. `tracegale_provisioned()` says whether there's anything to connect with.
- **Report errors** as a negative `tracegale_error`, with your own code in `*detail` that says which step failed. It's often the
  only clue in a device's log.
- **Try again inside `exchange` only if nothing was sent.** Once any of a message may have reached the server, return the error.
  Sending it again yourself can count metrics, or a failed update, twice.

> [!CAUTION]
> **Does your modem check the chain, or only encrypt?** Many need a setting for it, and connect to anyone without it. The CA that
> devices get signs nothing but your server's certificate, so a modem that can check the chain but not the host name is still safe. One that
> can't check the chain isn't: use it as a plain TCP link, and let Tracegale do TLS on the device.

Even an impostor can't make a device run its firmware, since MCUboot checks the signature. But it would receive logs and crashes.

### Optional parts

| Part | Use it for |
|---|---|
| `erase` | Removing the credentials from a modem that keeps its own copy, when the device is erased |
| `send` and `receive` | [Faster downloads](#how-long-an-update-takes), with several requests in flight. Not over a UART without flow control |
| `tg_identity_from_cert()` | The device's identity, for MQTT topics. Also set `CONFIG_TRACEGALE_BINDING_MQTT=y`, so the device takes the server's MQTT port |
| `CONFIG_TRACEGALE_STACK_SIZE` | A driver with line buffers. With `CONFIG_TRACEGALE_AUTOSTART`, calls come from Tracegale's thread, with 2,048 bytes by default. `stack free` in `tracegale status` shows what was left |

### A connection that never waits

`open`, `exchange` and `close` wait inside your driver, which is simplest, and right with Tracegale's own thread or
`tracegale_check_in()`. If your own loop runs `tracegale_run_engine()`, it's held up for as long as they take. To avoid that, provide
`tg_link_get()` instead of `tg_transport_get()`:

| Function | What it does |
|---|---|
| `open`, `send`, `receive` | Start, or go on with, what they're asked for, and return `TG_LINK_BUSY` until it's done. Tracegale calls again a few milliseconds later |
| `close` | Disconnects, or stops connecting |
| `wait` | Optional. Sleeps until something has come, where waiting is fine |
| `erase` | Optional, as above |

Tracegale counts the time, and closes a connection that takes too long.

### Check your connection

Build with `CONFIG_TRACEGALE_SHELL_TEST=y`, provision the device for a server that's running, and let Tracegale try your connection:

```console
uart:~$ tracegale test link
```

It takes a minute or two, and says what's wrong. Nothing changes on the server. Without Tracegale's own thread, the
command needs `CONFIG_SHELL_STACK_SIZE` of at least 4,096.

| It tries | Which finds |
|---|---|
| A check-in | A connection that doesn't work at all, and how long each part takes |
| Every byte value, both ways | A modem in text mode, or one that ends a message at a control character |
| The largest message | Buffers that are too small |
| Several messages at once, if you provide `send` and `receive` | Replies that get lost |
| Five connections in a row | Sockets that aren't given back |
| `close` while it connects, with `tg_link_get()` | A driver that can't stop |
| **A CA that isn't your server's** | **A modem that never verifies the server.** With that mistake, everything else works |

Without a shell, set `CONFIG_TRACEGALE_LINK_CHECK=y` and call `tracegale_check_link()`. Leave both out of products.

> [!IMPORTANT]
> **It can't try a wrong server name,** since your server has only the right one. [The test server](../protocol/README.md#check-your-own-device-code)
> can, with `--impostor name`, and the device must refuse it.

### A link that's usually off

Set `CONFIG_TRACEGALE_LINK_UP_AT_BOOT=n`, and check in when the link is up:

```c
modem_power_on();
int rc = tracegale_check_in(K_SECONDS(120)); /* one attempt, which sends what's waiting; 0 if it worked */
modem_power_off();
```

While the link is down, Tracegale makes no attempts, so none fail, and `tracegale status` says `waiting for link`.

| Call | What it does |
|---|---|
| `tracegale_check_in()` | One attempt. Joins one that's already under way. Returns `-TRACEGALE_ERR_NOT_PROVISIONED` at once without credentials |
| `tracegale_link_set(true)` | Says the link is up for longer. A check-in that came due meanwhile is made at once |

> [!IMPORTANT]
> **With updates,** a new image's trial time (`CONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S`) counts from when the application first
> has the link, so a good image isn't reverted while its link is off by design. But an image that never brings the link up is
> never reverted by Tracegale: your own watchdog or checks have to catch that.

If your firmware can tell a good image sooner than a check-in can, [confirm it yourself](#updates-and-your-application).

### Keeping reports off a costly link

`tracegale_mute(TRACEGALE_PRIORITY_HIGH)` holds back metrics and logs, for example while on a roaming SIM, and check-ins,
crash reports and updates go on. `tracegale_mute(0)` lets them go again, and what waited goes at the next check-in: metrics
keep counting, and log records wait in the log buffer, which drops the oldest once full. Nothing is stored, so each boot
starts with nothing muted. `tracegale mute 2` in the shell does the same, and `tracegale status` shows it.

| Priority | Work |
|---|---|
| `TRACEGALE_PRIORITY_HIGH` (2) | Crash reports and updates |
| `TRACEGALE_PRIORITY_LOW` (1) | Metrics and logs |

`tracegale_mute(3)` holds back crash reports and updates as well; an image on trial is still confirmed once a check-in
reaches the server.

## Links
<!-- icon: lucide/radio-tower -->
<!-- summary: Ethernet, Wi-Fi and cellular, and how each is tested. -->

Tracegale uses whatever carries the application's sockets, with no code for any one link. CI builds it on each:

| Link | Built and tested with |
|---|---|
| **Ethernet** | End-to-end tests on emulated boards, over an emulated controller |
| **Wi-Fi** | The ESP32, ESP32-S3 and ESP32-C3, with Zephyr's own driver |
| **Cellular** | Zephyr's modem driver (`CONFIG_MODEM_CELLULAR`) and PPP. `samples/connect/overlay-cellular.conf` has the lines to add. Set your SIM's access point with `CONFIG_MODEM_CELLULAR_APN`. Built for an LTE-M module and for an LTE Cat 1 bis module on the nRF93M1 DK, where TLS, enrollment and the device's key stay on the board's own processor |

A link can come up slowly: see [When the network comes and goes](#when-the-network-comes-and-goes).

### IPv6

Many cellular networks have nothing else. Set `CONFIG_NET_IPV6=y` in your application, and give the server's name an IPv6 address (an `AAAA` record). Where your operator
translates (NAT64), a server with IPv4 alone works too. The server needs no setting: Docker listens on the machine's IPv6 addresses as well.

With both `CONFIG_NET_IPV4` and `CONFIG_NET_IPV6`, the device tries each address of the server until one works. One that doesn't costs it the connection's
timeout, 3 seconds by default, at every check-in. So build with only the kind that your network has, if you know it.
[Tested](../reports/2026-12-26-ipv6.md) over HTTPS and MQTT, updates included.

### Cellular

Zephyr's modem driver finds the network again after a lost signal, and dials again after a dropped call.

**Give it larger buffers, or it loses data.** With its defaults, what comes at the serial port's full speed loses its end. The server's
certificate then never arrives whole, so not even enrollment works:

| Zephyr | Set | RAM |
|---|---|---|
| v4.3 and later | `CONFIG_MODEM_CMUX_WORK_BUFFER_SIZE_EXTRA=256` | 1 KB |
| v4.2 | `CONFIG_MODEM_CMUX_WORK_BUFFER_SIZE=1500` and `CONFIG_MODEM_CELLULAR_UART_BUFFER_SIZES=2048` | 9 KB |
| v4.1 and v3.7 | `CONFIG_MODEM_CELLULAR_CMUX_MAX_FRAME_SIZE=1500`, `CONFIG_MODEM_CELLULAR_CHAT_BUFFER_SIZES=1500` and `CONFIG_MODEM_CELLULAR_UART_BUFFER_SIZES=2048` | 9 KB |

**On NB-IoT and 2G, wait longer.** An answer can take several seconds there, and Zephyr expects it sooner:

| Set | Why |
|---|---|
| `CONFIG_NET_SOCKETS_CONNECT_TIMEOUT=15000` | A connection is given up after 3 s. Then the device can fail to connect every time, with error 3 and detail 116 |
| `CONFIG_NET_TCP_INIT_RETRANSMISSION_TIMEOUT=3000` | TCP sends everything again after 0.2 s. With this, an update took 53% less data on NB-IoT and 32% less on 2G, for 20% and 15% more time |

Tracegale raises `CONFIG_NET_BUF_TX_COUNT` from 16 to 24 by itself, since a full message never got through with 16. The build stops if
you set too few.

**A modem can hang.** It answers nothing then, and the driver doesn't notice: only check-ins that keep failing show it. So have your
application switch it off and on:

```c
/* Every second or so, on a thread of your own. */
while (tracegale_get_event(&event)) {
	if (event.kind == TRACEGALE_EVENT_CHECKED_IN) {
		failures = 0;
	} else if (event.kind == TRACEGALE_EVENT_FAILED) {
		failures += 1 + event.missed;
	}
}
if (failures >= 3) {
	failures = 0;
	pm_device_action_run(modem, PM_DEVICE_ACTION_SUSPEND);
	pm_device_action_run(modem, PM_DEVICE_ACTION_RESUME);
}
```

All of this is tested with a simulated modem, which loses its signal, drops the call and hangs in the middle of an update.

## The nRF Connect SDK
<!-- icon: lucide/microchip -->
<!-- summary: Supported versions, and the nRF91 series, whose modem keeps the credentials. -->

It works as on upstream Zephyr: add the module to the SDK's `west.yml`, and `CONFIG_TRACEGALE=y` to `prj.conf`. The SDK's sysbuild,
MCUboot and flash layout need no changes, so updates are on wherever MCUboot is.

| SDK | Built on | Checked |
|---|---|---|
| v3.4 (v3.4.3) | Zephyr v4.4 | In CI and locally |
| v3.3 (v3.3.5) | Zephyr v4.3 | Locally |
| v3.1 (v3.1.1) | Zephyr v4.1 | Locally |
| v3.0 (v3.0.2) | Zephyr v4.0 | Locally |
| v2.9 (v2.9.3) | Zephyr v3.7 | Locally. The update unit tests don't run, because that SDK builds MCUboot its own way |

SDK v2.6 and older aren't supported: their Zephyr is older than v3.7.

> [!TIP]
> **Which file do I upload for an update?** `zephyr.signed.bin`. The `firmware.signed.bin` inside the SDK's `dfu_application.zip` is
> the same file.

### The nRF91 series

Its modem does TCP and TLS itself, through Nordic's modem library (`CONFIG_NRF_MODEM_LIB`), and keeps the credentials, at
`CONFIG_TRACEGALE_SEC_TAG`. Tracegale adds no TLS library. `samples/connect/overlay-nrf-modem.conf` shows what such an application has.

**It can [enroll](#enrollment)**, as other devices do. The modem makes the device's key pair itself (`AT%KEYGEN`), so the private
key never leaves it, and the device needs no elliptic curve code of its own.

**LTE goes offline for a moment for each change.** The modem refuses new credentials while LTE is on, so Tracegale sends
`AT+CFUN=4`, makes the change, then returns the modem to the mode it was in. It happens only when something changes: twice when a
device enrolls (to make its key and write the claim, then to write its certificate), and when it's provisioned or erased by hand.

- **Managing LTE yourself?** Define `tracegale_modem_offline(bool offline)`, and Tracegale calls it instead. For example, with
  LTE link control:

  ```c
  int tracegale_modem_offline(bool offline)
  {
          return offline ? lte_lc_offline() : lte_lc_normal();
  }
  ```

- **Two security tags:** the device's credentials at `CONFIG_TRACEGALE_SEC_TAG`, and while it enrolls, the enrollment key's claim
  at `CONFIG_TRACEGALE_CLAIM_SEC_TAG`, emptied once it has its certificate. Both must differ from your application's.
- **Erase** deletes them from the modem too.
- **The private key stays only in the modem.** If the modem loses it, the device must be provisioned or enrolled again, and its
  log says so.
- **Restarts write nothing,** given settings storage: Tracegale keeps a hash of what it wrote. Without it, it writes at every boot.
- **Turn off Zephyr's network stack** (`CONFIG_NET_NATIVE=n`), as the overlay does. It saves about 56 KB of flash.

| On `nrf9151dk`, SDK v3.4.3 | Flash | RAM |
|---|---|---|
| HTTPS | 37,024 bytes | 19,622 bytes |
| MQTT | 37,884 bytes | 19,308 bytes |

4 KB of that RAM is the SDK's own buffer for writing to the modem. Other modems that offload sockets aren't supported yet.

## When the network comes and goes
<!-- icon: lucide/wifi-off -->
<!-- summary: How often devices check in, and how they try again. -->

| When | What Tracegale does |
|---|---|
| All is well | Checks in every hour (`CONFIG_TRACEGALE_CHECKIN_INTERVAL_S`) |
| An attempt fails | Waits 5 seconds, then twice as long each time, up to an hour (`CONFIG_TRACEGALE_BACKOFF_MAX_S`), with a random part so a fleet doesn't retry in step |
| The network comes back after a failure | Tries again within 30 seconds (`CONFIG_TRACEGALE_NET_WAKE_JITTER_S`), at a random moment. Needs Zephyr's connection manager (`CONFIG_NET_CONNECTION_MANAGER`). `CONFIG_TRACEGALE_NET_WAKE=n` turns it off |
| The link flaps on a device that's connected | Nothing: it keeps its schedule |

Without the connection manager, your application can say when the link is up with `tracegale_link_set()`, and check in with
`tracegale_check_in()`. See [Your own connection](#your-own-connection).

## Enrollment
<!-- icon: lucide/key-round -->
<!-- summary: Devices get their own certificate on first boot, with nothing copied by hand. -->

The easy way to give devices their credentials. In the web app, under **Devices**, **Enrollment keys**, make a key. You get:

| | What it is | Secret? |
|---|---|---|
| **Build file**, `tracegale.conf` | The server's host, ports and CA, and the key's claim certificate | No. Commit it |
| **Token**, `tge_` and 43 characters | Shown once | **Yes** |

Build with the file, and give the devices the token:

<!-- tabs -->

#### Built in

Nothing to do on each device. Keep `tracegale-token.conf` out of your repository.

```sh
echo 'CONFIG_TRACEGALE_ENROLL_TOKEN="tge_..."' > tracegale-token.conf
west build -b <board> <app> -- -DEXTRA_CONF_FILE="tracegale.conf;tracegale-token.conf"
```

#### In the shell

Once on each device. The image holds no secret.

```console
uart:~$ tracegale enroll tge_...
```

#### From code

Such as in a factory test jig.

```c
tracegale_enroll(token);
```

<!-- /tabs -->

<details>
<summary>Can other tools read the build file?</summary>

Yes. Its format stays the same through every 1.x version, so a build without Kconfig can read it too:

- Each setting is one line, `NAME=value`. Lines that start with `#` are comments.
- Text is in double quotes, with no quotes or backslashes inside. Numbers and `y` have no quotes.

| Name | Value |
|---|---|
| `CONFIG_TRACEGALE_ENROLL` | `y` |
| `CONFIG_TRACEGALE_SERVER_HOST` | The name or address to connect to, and to check the server's certificate against |
| `CONFIG_TRACEGALE_SERVER_PORT_HTTPS` | A number |
| `CONFIG_TRACEGALE_SERVER_PORT_MQTT` | A number |
| `CONFIG_TRACEGALE_SERVER_CA` | The server's CA certificate: DER, in base64 |
| `CONFIG_TRACEGALE_ENROLL_CERT` | The key's claim certificate: DER, in base64 |

Skip names you don't know, because a later version may add some.

</details>

### What happens on first boot

```mermaid
sequenceDiagram
    participant D as Device
    participant S as Server
    D->>D: Makes its own key pair
    D->>S: My serial number and public key
    alt Added straight away
        S-->>D: Your certificate
    else Waits for approval
        S-->>D: Ask again in a minute
        Note over S: Someone approves it
        D->>S: Asks again
        S-->>D: Your certificate
    end
    D->>S: First check-in
```

The private key never leaves the device. The device appears under **Devices**, named after its serial number: the chip's own ID
from Zephyr's `hwinfo` driver, in hexadecimal. A board without one makes a random serial, and keeps it. `tracegale status` shows it.

### After an erase, or a delete

| What happened | What the device does |
|---|---|
| **Its settings were erased** | Makes a new key and asks again. A known serial with a new key always waits for approval, so the token alone can't take over a device |
| **It was deleted on the server** | Is refused with `not_authorized`, and doesn't enroll again by itself. Allow it on the server, then erase its credentials with `tracegale_provision_erase()`, `tracegale erase` or a flash erase |

### What it needs

- `CONFIG_SETTINGS` with a backend. Without it the build warns, and enrollment is off.
- P-256 key generation: PSA Crypto from Zephyr v4.0 and on the nRF Connect SDK, Mbed TLS's elliptic curves on v3.7. Tracegale's own
  TLS brings them. With a custom transport, `CONFIG_TRACEGALE_ENROLL` does.
- `CONFIG_TRACEGALE_MAX_MESSAGE` of at least `CONFIG_TRACEGALE_CRED_MAX_SIZE` + 64, the default with enrollment.
- On the nRF91 series, nothing more: the modem makes the key. See [the nRF91 series](#the-nrf91-series).

It costs 4,588 bytes of flash and 152 bytes of RAM on `nrf52840dk` with Zephyr v4.5, and 5,224 bytes of flash and 896 bytes of
RAM on `nrf9151dk` with the nRF Connect SDK v3.4.2. Without updates, the message buffer also grows
from 512 to 640 bytes.

> [!WARNING]
> **Keep the token safe.** It can add devices to its project, and nothing else. If it leaks, revoke the key and make another;
> devices it enrolled keep working. Built in, anyone with the image has it. For images you publish, choose **Wait for approval**
> when you make the key, or use the shell.

## Provisioning by hand
<!-- icon: lucide/terminal -->
<!-- summary: Give one device its server and credentials through the shell, or from code. -->

For a few devices, or a transport that can't [enroll](#enrollment).

### Through the shell

These commands are off by default, since anyone who reaches the shell could point the device at another server:

```ini
CONFIG_TRACEGALE_SHELL_PROVISION=y
```

The web app's **Add a device** page gives the commands, filled in:

```sh
tracegale hide
tracegale cred ca clear
tracegale cred cert clear
tracegale cred key clear
tracegale server fleet.example.com 8443
tracegale cred ca <base64>
tracegale cred cert <base64>
tracegale cred key <base64>
tracegale commit
```

| Command | What it does |
|---|---|
| `hide` | Shows nothing of what's typed until `commit`, so the private key stays out of the terminal's scroll-back. From 1.0.0-rc.3 to rc.27 it showed stars, but [could show a line that a log message interrupted](upgrading.md#from-100-rc27-to-100-rc28) |
| `cred ... clear` | Starts a credential again, so pasting everything twice is safe |
| `cred ...` | Adds a piece of up to 120 bytes, and reports the total so far. Shell lines are cut at 256 characters by default |
| `commit` | Checks that each credential is whole, that the key belongs to the certificate, and that TLS can load them. If not, it fails with error 12, the log says which, and nothing changes |

> [!WARNING]
> **The private key passes through your clipboard.** Clear it afterwards, and don't keep the commands in a file. The lines also
> stay in the shell's history, in RAM, until the device restarts. With [enrollment](#enrollment), no key is typed at all.

### From code

With `tracegale_provision_server()`, `tracegale_provision_credential()` and `tracegale_provision_commit()`. Certificates are in DER
form.

### Where credentials are kept

With `CONFIG_SETTINGS`, they're stored, and survive a reset. Otherwise, the application provides them at each boot.

Settings storage isn't encrypted, unless your hardware does it. Someone with the device in hand could read its key. That exposes
only this device, since each has its own, and you can revoke it.

> [!IMPORTANT]
> **Turn on your chip's readout protection before a product leaves you.** Without it, anyone with a debugger reads the device's key and
> your firmware, and with an enrollment token built in, that too.

A crash report holds the crashing thread's registers and stack, and so whatever your application had there. Tracegale leaves no keys on a
stack. Leave `CONFIG_DEBUG_COREDUMP_MEMORY_DUMP_LINKER_RAM` off, though: it sends all of the RAM, and the device's key with it.

### Random numbers

TLS is only as safe as its random numbers. Where upstream Zephyr has no driver for a chip's generator, such as on the nRF5340's
application core, Tracegale stops the build rather than ship TLS that an attacker could break.

- Enable the chip's generator in the devicetree, and its driver, if it has one.
- Or build with the vendor's SDK, such as the nRF Connect SDK for the nRF5340.
- Or provide a driver.

Only emulators may set `CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y`. On the nRF91 series, the modem uses its own generator.

## Crash reports
<!-- icon: lucide/bug -->
<!-- summary: How a crash is kept, sent and decoded, and its limits. -->

On by default on Arm Cortex-M, RISC-V (which includes the ESP32-C3 and C6) and Xtensa (the ESP32, ESP32-S2 and ESP32-S3).

> [!IMPORTANT]
> **Upload `zephyr.elf` for every build you ship.** The server needs it to decode a crash. Crashes that arrive first wait for it.

When the device crashes:

1. Zephyr writes a coredump: the registers, and the crashing thread's stack.
2. Tracegale keeps it, with the image's build ID, in RAM that a restart doesn't clear. No flash partition is needed.
3. The device restarts.
4. At its next check-in it sends the crash, and erases it once the server has it all. A dropped connection goes on where it stopped.
5. If that check-in fails, the crash is also [saved in settings storage](#keeping-a-crash-through-a-power-loss).

| Option | Default | What it does |
|---|---|---|
| `CONFIG_TRACEGALE_CRASH` | `y` on Cortex-M and RISC-V | Crash reports |
| `CONFIG_TRACEGALE_CRASH_RAM_SIZE` | 2048 | RAM kept for a crash, used all the time. A larger crash keeps the registers and the newest part of the stack, which is usually enough |
| `CONFIG_TRACEGALE_CRASH_KEEP` | `y` with `CONFIG_SETTINGS` | Save a crash that couldn't be sent, so it survives a power loss |
| `CONFIG_TRACEGALE_CRASH_REBOOT` | `y` | Restart after a fatal error. Turn it off if your application has its own `k_sys_fatal_error_handler()`, and restart from there. Off by itself with the nRF Connect SDK's `CONFIG_RESET_ON_FATAL_ERROR` |
| `CONFIG_TRACEGALE_BUILD_ID` | `y` | A GNU build ID in the image, 36 bytes of flash |
| `CONFIG_TRACEGALE_SHELL_TEST` | `n` | `tracegale test crash` and `tracegale test fault`, to check the whole path. Also `tracegale test link`, to [check your own connection](#check-your-connection) |

### A way out of a crash loop

A bad build can crash every device that runs it, seconds after each start. The update that mends it then has to come in the time between
two crashes. Tracegale makes the most of that time:

- An update that's waiting comes before metrics and logs.
- The download goes on from the byte where the crash cut it off.
- When the network comes up, the device checks in at once, without the usual random wait. After a failure, its waits don't grow.

An update of 285 KB got through to every board we had crash like this:

| Network | Crashes after | Updated after |
|---|---|---|
| Wi-Fi | 10 s | 31 s |
| LTE-M | 15 s | 1.9 min |
| 2G | 30 s | 5.8 min |
| NB-IoT | 45 s | 18.8 min |

When a whole fleet crashes, the server has the devices take turns, so that each one's download gets to its end: [Updates for a large fleet](../server/scale.md#updates).

**Help it in your application.** A device that crashes before it's connected can't be reached at all. So from the third crash in a row, start
only what the network needs:

```c
int main(void)
{
	start_network();
	if (tracegale_crashes_in_a_row() < 3) {
		start_sensors();
		start_display();
	} else {
		/* Something above crashes. Without it, the update that mends it can come. In an hour, try it all again. */
		LOG_WRN("Only the network, after %u crashes in a row", tracegale_crashes_in_a_row());
		k_work_schedule(&restart_work, K_HOURS(1));
	}
```

A reset by a watchdog counts as a crash. A run that lasts ten minutes ends the row, and so does a power cut, a restart of your own, or an update. If you
have your own `k_sys_fatal_error_handler()` and use one of Zephyr's coredump backends, call `tracegale_crashed()` there.

### Keeping a crash through a power loss

A device can crash while its network is down, wait hours, and lose power. So with `CONFIG_TRACEGALE_CRASH_KEEP`, a crash that
couldn't be sent is saved in the application's settings, as `tracegale/crash`. It needs no partition of its own.

| When | What happens |
|---|---|
| The first check-in with a crash waiting fails | It's saved, from Tracegale's thread. Nothing is written while the device is crashing |
| At boot, with no crash in RAM | It's loaded, and deleted if its checksum is wrong |
| The server has it, or refused it for good | It's deleted. `tracegale erase` deletes it too |
| A second crash comes | Flash keeps the oldest and RAM the newest, so a device that keeps crashing writes flash once |

The saved crash has its own build ID, so it's decoded with the right file even after an update.

**Check in your application:**

- [ ] **Room.** The storage must take one value of `CONFIG_TRACEGALE_CRASH_RAM_SIZE` + 48 bytes, 2,096 by default. NVS, ZMS and FCB
      do, and are tested. The file backend is untried.
- [ ] **Not a 256-byte backend.** TF-M's protected storage and the retention backend can't hold it: the save fails with a warning,
      and the crash stays in RAM only.
- [ ] **Secrets.** The dump is memory, in flash that's unencrypted unless your hardware encrypts it. Turn the option off if that
      isn't acceptable.

### Using one of Zephyr's coredump backends instead

Choose one, for example `CONFIG_DEBUG_COREDUMP_BACKEND_FLASH_PARTITION=y` with a `coredump_partition` in the devicetree. Tracegale's
own store turns off, and it sends what that backend stored. It survives any reset, even on a chip that clears RAM. But:

- The build ID sent is the running image's, so a crash sent after an update is decoded with the wrong file.
- Two identical crashes count as one.
- A dump larger than the server accepts is refused, not cut to fit.

With a backend that can't be read back, such as the logging one, nothing is sent.

### Limits

| Limit | Details |
|---|---|
| **A power loss before the crash is saved** loses it | Usually a matter of seconds. With `CONFIG_SETTINGS` off, any power loss does. So does a chip or bootloader that clears RAM at reset |
| **Zephyr v3.7** gives short backtraces | The crashing function and its caller on Cortex-M, and only the crashing function on RISC-V. v4.4 and later give them in full |
| **Several crashes before a check-in** | The newest replaces the one in RAM. With one kept in flash, the first and the newest survive |
| **A coredump holds memory** | It can include secrets. It travels over TLS, and viewers can't download it |

## Over-the-air updates
<!-- icon: lucide/refresh-cw -->
<!-- summary: What turns updates on, what happens on the device, and how long it takes. -->

Updates are on by default when the build has all of these. If not, the build warns, and says why.

- [ ] MCUboot with two image slots. With sysbuild, Tracegale adds it on every board that has a `boot_partition`
- [ ] A signing key of your own
- [ ] Settings storage: `CONFIG_SETTINGS` with a backend, `CONFIG_FLASH` and `CONFIG_FLASH_MAP`. If your application fills it, updates stop until
  there's room again, and the server shows them as failed for storage

> [!CAUTION]
> **In a product, set `CONFIG_TRACEGALE_OTA_REQUIRED=y`.** The build then fails if updates are off, instead of printing a warning that's
> easy to miss. A device shipped without updates can never be given them.

Tracegale only moves bytes. **MCUboot alone decides whether an image runs,** by checking its signature with a key the server never
has. A breached server can offer a wrong image, but can't make a device run it.

### Before you ship

**Use your own signing key, and keep it offline.** MCUboot's development key is public, so anyone could sign firmware for your
devices. Tracegale leaves updates off with it, and the server refuses such images.

1. Make a key:

```sh
imgtool keygen -k signing-key.pem -t ecdsa-p256
```

2. Name it in `sysbuild.conf`:

```ini
SB_CONFIG_BOOT_SIGNATURE_KEY_FILE="/path/outside/the/repository/signing-key.pem"
```

3. If sysbuild doesn't see Tracegale, as with the submodule method and `CMakeLists.txt`, add these too:

```ini
SB_CONFIG_BOOTLOADER_MCUBOOT=y
SB_CONFIG_BOOT_SIGNATURE_TYPE_ECDSA_P256=y
```

> [!WARNING]
> **The key in a shipped device is there for good.** MCUboot can't be updated over the air. The server accepts ECDSA P-256,
> Ed25519, RSA-2048 and RSA-3072 keys.

For every release:

| Do this | Why |
|---|---|
| **Raise the version** in the `VERSION` file | A device refuses an older one. One of the same version with other contents, such as a CI build, is taken |
| **Upload** `build/<application>/zephyr/zephyr.signed.bin` | It's the image exactly as it's written to the second slot. For [encrypted images](#encrypted-images), `zephyr.signed.encrypted.bin` |
| **Check the hardware name** | The server offers a release only to devices that report exactly its name, which is the board target by default |

> [!IMPORTANT]
> **Two products on one board target?** Give each its own `CONFIG_TRACEGALE_HARDWARE`, such as `"sensor-hub/rev-b"`, so that neither is
> offered the other's image. Do the same for hardware revisions that differ by a snippet, an overlay or a signing key.

### Encrypted images

Nobody who gets the file can read the firmware in it: not from the server, a backup or a build machine. MCUboot decrypts it as it
installs it. In `sysbuild.conf`, with a key of your own:

```ini
SB_CONFIG_BOOT_ENCRYPTION=y
SB_CONFIG_BOOT_ENCRYPTION_KEY_FILE="/path/outside/the/repository/encryption-key.pem"
```

> [!CAUTION]
> **Upload `zephyr.signed.encrypted.bin`.** The `zephyr.signed.bin` beside it is **not** encrypted: never upload that one. The release's
> page on the server says **Encrypted** for the right one.

> [!CAUTION]
> **Correct MCUboot before you build it for a product.** With swap using offset, the default on most chips since Zephyr v4.3, a power cut while
> it swaps the last sector does harm. In a device's **first** encrypted update, the device never starts again without a cable. In a later one it
> starts, but can't go back to the old image. It's [known](https://github.com/mcu-tools/mcuboot/issues/2991), not yet corrected in MCUboot 2.5.2,
> and [measured here](../reports/2027-01-01-cut-at-the-last-sector.md). In your workspace's folder:
>
> ```sh
> git -C bootloader/mcuboot apply <tracegale>/firmware/patches/mcuboot-swap-offset-last-sector.patch
> ```
>
> `<tracegale>` is where this repository is on your machine. Swap using move doesn't have the fault:
> `SB_CONFIG_MCUBOOT_MODE_SWAP_USING_MOVE=y`. Devices that are out already have the MCUboot they were made with.

> [!WARNING]
> **Turn on your chip's readout protection.** Every device with the same bootloader holds the same decryption key in its flash.

- MCUboot must be built with encryption from the start, and needs more flash for it. It can't be added over the air.
- The server checks the version and the signature, but not the contents, since it never has the decryption key. MCUboot does.
- `CONFIG_TRACEGALE_OTA_ENCRYPTED` is on by default when the build encrypts. Tracegale needs no key: it knows the running image by a
  hash of its header and signature.
- An image programmed over a cable isn't known to Tracegale. If a rollout offers the same one, the device installs it once more.

### Moving from another updater

The first image with Tracegale arrives through your old updater. If that asks MCUboot for a test rather than a permanent install,
Tracegale looks after the trial as if the image were its own:

- **It keeps the image** after the first check-in that works. With `CONFIG_TRACEGALE_OTA_CONFIRM=n`, your code does.
- **Or it brings the old one back:** after `CONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S` without that, it restarts the device. One that isn't
  provisioned yet, or still waits to be approved, is left alone.
- **Until then the second slot isn't touched,** since it holds the image to go back to. An update that waits on the server comes after.

The log calls it update 0. If the old updater stays, with a rule of its own for keeping an image, set `CONFIG_TRACEGALE_OTA_CONFIRM=n` and
confirm images in your own code.

Keep `CONFIG_TRACEGALE_HARDWARE` and the signing key as the devices' bootloaders expect. Stop the old updater from writing the second
slot, or [share it](#updates-and-your-application).

### What happens

```mermaid
flowchart TD
    A["Check-in: an update may be waiting"] --> B["Offer: size, SHA-256, version"]
    B --> C{"Fits, newer,<br/>not failed before?"}
    C -- no --> X["Declined, flash untouched"]
    C -- yes --> D["Download into the second slot"]
    D --> E{"SHA-256 matches?"}
    E -- no --> Y["Reported as damaged"]
    E -- yes --> F["Restart: MCUboot checks<br/>the signature and swaps"]
    F --> G["New image runs on trial"]
    G --> H{"Checked in within<br/>15 minutes?"}
    H -- yes --> I["Confirmed: it stays"]
    H -- no --> J["Restart: the old image<br/>comes back"]
```

<details>
<summary>Every step in detail</summary>

1. The server's reply to a check-in says that an update may be waiting. Only then does the device ask, so an up-to-date fleet sends
   nothing extra.
2. The device declines an image that doesn't fit the slot, that it already runs, or that failed on it
   `CONFIG_TRACEGALE_OTA_MAX_ATTEMPTS` times.
3. It notes in settings storage which image the slot is for, and downloads pieces of `CONFIG_TRACEGALE_MAX_MESSAGE` less 25 bytes. It
   erases the slot just ahead, 32 KB at a time (`CONFIG_TRACEGALE_OTA_ERASE_STEP`). Nothing is written unless the first piece starts an
   MCUboot image that's not older than the running one. The log shows each tenth.
4. It checks the SHA-256 of what's in the slot, erases the slot's end, where MCUboot's request goes, asks MCUboot to try the image, and
   restarts.
5. MCUboot checks the signature and swaps the images. The new one runs **on trial**.
6. After its first check-in that works, Tracegale confirms it. It can start, join the network and reach the server, so it can be
   replaced if it's bad in another way.
7. If it isn't confirmed within `CONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S`, 15 minutes, the device restarts and MCUboot brings the
   previous image back. So does any other restart during the trial. On a [link that's usually off](#your-own-connection), the time
   counts from when the application first has the link.
8. The device tells the server how it ended, and keeps the outcome in settings storage until it has.

</details>

### When something interrupts it

| What happens | What the device does |
|---|---|
| The connection drops | Continues from the same byte at its next check-in |
| The power goes off during the download | Finds its place from what's in flash, and sends for at most one page and one message again |
| The firmware crashes during the download | Continues from the same byte after the restart. More: [a way out of a crash loop](#a-way-out-of-a-crash-loop) |
| The power goes off during MCUboot's swap | MCUboot finishes the swap at the next start. With [encrypted images](#encrypted-images), correct MCUboot first |
| The download is damaged | Never asks MCUboot to try it. Reported as `damaged` |
| The image is signed with another key | MCUboot refuses it, and the running image stays. Reported as `not_started` |
| The new image crashes, hangs or can't reach the server | The previous image comes back. Reported as `reverted` |
| The rollout is stopped or changed during a download | Asks again. The same image goes on, and another starts over |
| Another updater, such as MCUmgr, wrote the slot | Notices, and starts over. Better: call `tracegale_update_abandon()` before the other updater starts |

### Protection against a server that misbehaves

These limits are in the device, so they hold even if the server is breached or has a bug.

| Limit | Details |
|---|---|
| **No older images** | Refused before anything is written, so an old release with a known fault can't be put back. `CONFIG_TRACEGALE_OTA_DOWNGRADE=y` allows them |
| **Three tries for each image** | After `CONFIG_TRACEGALE_OTA_MAX_ATTEMPTS` failures, it's declined without a download |
| **A wait after a failure** | An hour (`CONFIG_TRACEGALE_OTA_HOLD_S`), twice as long after each further one in a row, up to a day. An update that works ends it. A download under way isn't held back |

<details>
<summary>How does a device without a clock count the wait?</summary>

It adds up its running time across restarts, saved every twelfth of the wait, between 10 seconds and 5 minutes. Each restart counts as
that much too. So a device that restarts often, such as one on solar power that browns out every evening, still gets through.

</details>

### Options

| Option | Default | What it does |
|---|---|---|
| `CONFIG_TRACEGALE_OTA` | `y` with MCUboot and settings storage | Over-the-air updates |
| `CONFIG_TRACEGALE_OTA_REQUIRED` | `n` | Fail the build if updates are off. Turn it on for products |
| `CONFIG_TRACEGALE_OTA_ENCRYPTED` | `y` when the build encrypts its image | Install encrypted images |
| `CONFIG_TRACEGALE_OTA_CONFIRM` | `y` | Confirm a new image after its first check-in that works. Turn it off to confirm in your own code with `boot_write_img_confirmed()`, after your own checks |
| `CONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S` | 900 | How long a new image has to be confirmed before the device restarts into the previous one. Allow for your slowest link. 0 never restarts |
| `CONFIG_TRACEGALE_OTA_DOWNGRADE` | `n` | Accept an image older than the running one |
| `CONFIG_TRACEGALE_OTA_MAX_ATTEMPTS` | 3 | Times one image is tried on a device |
| `CONFIG_TRACEGALE_OTA_HOLD_S` | 3600 | The wait after a failed update. 0 turns it off |
| `CONFIG_TRACEGALE_OTA_ERASE_STEP` | 32768 | Bytes of the slot erased at a time, just ahead of the download. 0 erases the whole slot first |
| `CONFIG_TRACEGALE_OTA_WINDOW` | 4 | Pieces asked for before the first reply, over HTTPS, MQTT or a custom transport with `send` and `receive`. 1 asks for one at a time |
| `CONFIG_TRACEGALE_OTA_BYTES_PER_CHECK_IN` | 0 | The most of an image downloaded in one check-in; the rest comes at the next. 0 is no limit |
| `CONFIG_TRACEGALE_LOAD_AT_BOOT` | `y` with updates and no Tracegale thread | Load stored state before `main()`, so a new image's trial starts at boot |
| `CONFIG_TRACEGALE_HARDWARE` | The board target, such as `nrf52840dk/nrf52840` | The name the device reports, which a release must be uploaded for. Up to 64 bytes |
| `CONFIG_TRACEGALE_MAX_MESSAGE` | 1024 with updates | Also the size of each piece of a download, and of one buffer in RAM |
### Updates and your application

| To | Use |
|---|---|
| **Hold a download back** | `tracegale_update_pause(true)`, while flash writes or traffic mustn't disturb the device. It returns once a write under way has finished. `tracegale_update_pause(false)` goes on from the same place |
| **Share the slot** with MCUmgr or another updater | `tracegale_update_pause(true)`, then `tracegale_update_abandon()`, before the other one writes. Without it, an image waiting to be installed that the other overwrote is reported as `not_started` |
| **Choose when to restart** | Your own `tracegale_update_restart()`, below |
| **Confirm an image yourself** | `CONFIG_TRACEGALE_OTA_CONFIRM=n`, then `boot_write_img_confirmed()` once your checks pass. Tracegale still restarts into the previous image if the time runs out |
| **See what's happening** | `tracegale_get_status()`: `update_state`, `update_offset`, `update_total` and `update_result`. After a restart, the offset reads 0 until the download goes on |
| **Follow each piece** | Your own `tracegale_update_progress(offset, total)`, for example to keep a link up only while an image is really arriving |

```c
void tracegale_update_restart(enum tracegale_restart_reason reason)
{
	if (motor_is_running()) {
		/* Not now. Tracegale asks again: after its next check-in to install, every minute to revert. */
		return;
	}
	if (reason == TRACEGALE_RESTART_REVERT) {
		/* The new image wasn't confirmed in time. Firmware that counts unexpected restarts marks this one as expected. */
		boot_counter_mark_expected();
	}
	sys_reboot(SYS_REBOOT_WARM);
}
```
- It's called again after every check-in for an install, and every minute for a revert.
- The image changes at the next restart, whatever causes it, even if the rollout was stopped meanwhile.
- If you can restart only at a moment of your own, look for `TRACEGALE_UPDATE_RESTART_PENDING` in `update_state` then.

> [!WARNING]
> **Don't call `LOG_PANIC()` in it if the console is USB.** It waits for the hardware, and with no terminal open that may never end.
> Tracegale's own version gives the log up to half a second, then restarts.

### How long an update takes

A download is one request and one reply for each piece of about 1 KB, so the round trip sets the rate, not the link's speed.

> [!TIP]
> **RAM to spare? Set `CONFIG_TRACEGALE_MAX_MESSAGE=4096`.** It made one team's downloads three times faster, and works on every
> link. Nothing above 4121 helps, because the server sends at most 4,096 bytes of an image in one reply.

Measured by outside teams on their own hardware:

| Device and link | Pieces | Requests at once | Image | Time |
|---|---|---|---|---|
| A Wi-Fi chip, MQTT | 1 KB | 1 | 852,119 bytes | 9 min 10 s |
| An LTE modem doing TLS, custom transport | 1 KB | 1 | 243,390 bytes | 126 s |
| An LTE modem over a 115,200 baud UART | 1 KB | 1 | 120 KB | 87 to 95 s |
| The same | 1 KB | 4 | 120 KB | 60 to 72 s, but the UART lost bytes 12 times |
| **The same** | **4 KB** | **1** | **120 KB** | **31 to 34 s** |

**Several requests at once.** Over HTTPS, MQTT, or a custom transport with `send` and `receive`, the device keeps 4 in flight
(`CONFIG_TRACEGALE_OTA_WINDOW`). Over HTTPS they're pipelined on the one connection, and answered in order.

| If | Then |
|---|---|
| You use Zephyr's own TCP | Raise `CONFIG_NET_TCP_MAX_RECV_WINDOW_SIZE` to about 4 KB, so several replies fit. With less it still works, with less gain |
| Your link is a UART without flow control | Ask for one piece at a time: leave out `send` and `receive`, or set `CONFIG_TRACEGALE_OTA_WINDOW=1`. Replies that arrive during a flash erase lose bytes |
| You raise `CONFIG_TRACEGALE_MAX_MESSAGE` | It costs a buffer that size in RAM. Each reply and its headers must fit `CONFIG_MBEDTLS_SSL_IN_CONTENT_LEN`, and a custom transport's own buffers |
| Wi-Fi is slow on an Espressif chip | Try turning off its power saving, which delays incoming packets until the next beacon |
| You pay for data | Count 1.7 times the image's size with pieces of 1 KB, and 1.3 times with 4 KB: [data](#data-and-flash-wear) |
| Your network never delivers large replies | Nothing to do: when a full-size piece times out before any has arrived since the restart, the device asks for 1 KB pieces until the next restart, and reconnects once to go on. It logs a warning when it does |

### Limits

**What can be updated**

- **The application's image only:** not MCUboot, and not a second image such as a network core's. Delta updates come after v1.
- **MCUboot's swap modes and overwrite-only work.** Overwrite-only keeps no previous image, so a bad one can't go back. Direct-XIP,
  RAM-load, single-application and firmware-updater modes turn updates off.

**The trial needs a network.** A good image that starts while the network is down for longer than the trial's time goes back, and is
offered again, up to the attempt limit. Choose `CONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S` for your link. With 0, only another restart
brings the previous image back. For a link that's off by design, see [Your own connection](#your-own-connection).

> [!WARNING]
> **Erasing flash stops the CPU on some chips.** On the nRF52 series, a 4 KB page takes about 85 ms, and a UART can lose characters.
> `CONFIG_SOC_FLASH_NRF_PARTIAL_ERASE` splits that into shorter steps.

> [!WARNING]
> **A watchdog fed by a `k_timer` can run out.** On chips such as NXP's i.MX RT, which run from the flash they erase, the kernel's time
> stands still during an erase. Feed it from a hardware timer, or give it well over 8 pages' worth. Don't set
> `CONFIG_TRACEGALE_OTA_ERASE_STEP=0` there: it erases hundreds of pages in a row.

<details>
<summary>Flash wear, settings and hashing</summary>

- **Wear:** one erase of the second slot for each attempt, and MCUboot's swap for each install.
- **Settings:** room for `tracegale/ota` (48 bytes), `tracegale/ota_erased`, `tracegale/ota_head` and `tracegale/ota_wait`, and with
  encrypted images `tracegale/ota_known0` and `tracegale/ota_known1` (68 bytes each). `tracegale erase` leaves them, since they
  describe the flash and not the server. `ota_erased` is written once for each erase step, and `ota_wait` every twelfth of a wait.
- **Hashing at boot:** with an update in progress, the running image is hashed once, at Tracegale's thread priority. It takes a few
  hundred milliseconds for a few hundred kilobytes, and pauses every 4 KB so that lower-priority threads run.

</details>

## Metrics
<!-- icon: lucide/chart-line -->
<!-- summary: What devices measure by themselves, and how to add your own values. -->

Each check-in sends a report of metrics, after any crash and before any update.

### What the firmware measures by itself

| Name | What it is | Needs |
|---|---|---|
| `uptime_s` | Seconds since the device started | Nothing |
| `heap_free` | Free bytes in the heap that `k_malloc()` uses | A heap: `CONFIG_HEAP_MEM_POOL_SIZE`, or a part of Zephyr that adds to it |
| `heap_low` | The fewest free bytes that heap has had since the device started | The same |
| `stack_low` | The least unused stack of any thread, in bytes | Nothing more: Tracegale turns on what it needs |
| `cpu_load` | How busy the CPU was in the period, in thousandths | `CONFIG_THREAD_RUNTIME_STATS=y` in your application |
| `net_sent`, `net_received` | Bytes the network stack sent and received in the period | `CONFIG_NET_STATISTICS_USER_API=y` in your application |
| `checkin_failures` | Attempts that failed in the period | Nothing |
| `checkin_ms` | How long the last check-in took, from opening the connection to the server's reply | Nothing |
Tracegale doesn't turn on CPU and network statistics for you, because they add work to every thread switch and to your network stack.

### Your own metrics

| Kind | For | A report holds |
|---|---|---|
| **Gauge** | A reading, such as a battery's voltage | The latest one, if it was set in the period |
| **Counter** | A total, such as how often a door opened | What was added since the last report, if anything |

```c
#include <tracegale/tracegale.h>

TRACEGALE_METRIC_GAUGE_DEFINE(battery_mv);
TRACEGALE_METRIC_COUNTER_DEFINE(door_opened);

void on_battery_reading(int millivolts)
{
	TRACEGALE_METRIC_SET(battery_mv, millivolts);
}

void on_door(void)
{
	TRACEGALE_METRIC_ADD(door_opened, 1);
}
```
- **Names:** 1 to 32 letters, digits and underscores, each used once. A longer one fails the build. In another file, write
  `TRACEGALE_METRIC_DECLARE(name);`.
- **Values:** 32-bit signed integers. Use smaller units for fractions, such as millivolts. A counter stops at the limit.
- **From any thread or interrupt.** Each call takes a spinlock for a few instructions.
- **Cost:** 16 bytes of RAM each. Up to 128 gauges and 128 counters are sent, in several messages if needed.
- **With `CONFIG_TRACEGALE_METRICS=n`** the macros compile to nothing.

### Nothing is lost when a report is

Values are given up only once the server has them. If the connection fails, or the server is busy, the next report covers both
periods. If the server refuses a report for another reason, such as being older than metrics, the values are dropped.

**Nothing a device reports can hold back its update.** If a crash, metrics or logs lose the connection, Tracegale connects again for the
update in the same check-in, and next time that report goes after the others.

### Options

| Option | Default | What it's for |
|---|---|---|
| `CONFIG_TRACEGALE_METRICS` | on | Reports of metrics |
| `CONFIG_TRACEGALE_METRICS_HEAP` | on | `heap_free` and `heap_low`. Turns on `CONFIG_SYS_HEAP_RUNTIME_STATS` |
| `CONFIG_TRACEGALE_METRICS_STACK` | on | `stack_low`. Turns on `CONFIG_INIT_STACKS`, `CONFIG_THREAD_MONITOR` and `CONFIG_THREAD_STACK_INFO` |
| `CONFIG_TRACEGALE_METRICS_STACK_LOCKED` | off | Measure the stacks with interrupts off. Needed if your application ends threads while it runs |

`cpu_load` is reported when the application has `CONFIG_THREAD_RUNTIME_STATS`, which Tracegale doesn't turn on because it adds
work to every thread switch. `net_sent` and `net_received` are reported when it has `CONFIG_NET_STATISTICS` and
`CONFIG_NET_STATISTICS_USER_API`; a modem that runs its own network stack isn't counted.

> [!IMPORTANT]
> **Does your application end threads while it runs?** Turn on `CONFIG_TRACEGALE_METRICS_STACK_LOCKED`. Stacks are otherwise measured
> with interrupts on, and a thread that ends meanwhile could be read after it's gone.

`CONFIG_INIT_STACKS` fills each stack with a pattern when its thread starts, which takes a little time.

### What metrics cost

On `nrf52840dk/nrf52840` with `samples/connect`:

| Zephyr | Flash | RAM |
|---|---|---|
| v4.5 | 2,152 bytes | 68 bytes |
| v4.4 | 2,164 bytes | 68 bytes |
| v3.7 | 2,236 bytes | 52 bytes |

Without `heap_free`, `heap_low` and `stack_low`, it's about 560 bytes of flash and 16 bytes of RAM less. In an application without a shell,
`stack_low` costs more, because the sample's shell already turns on what it needs. A report of only these is up to 45 bytes on the wire.

## Logs
<!-- icon: lucide/scroll-text -->
<!-- summary: What's sent, what stays on the device, and what's lost. -->

With `CONFIG_LOG=y`, Tracegale keeps what your firmware logs in RAM, and sends it with each check-in, after the metrics. Zephyr's
logging API and its other backends, such as the console, work as before.

> [!CAUTION]
> **Everyone with an account on the server can read logs.** Don't log secrets or personal data.

| What | How it works |
|---|---|
| **Levels** | Info and above. A module's own level applies first, so a debug record needs both its module at debug and `CONFIG_TRACEGALE_LOGS_LEVEL=4` |
| **Leaving modules out** | `CONFIG_TRACEGALE_LOGS_EXCLUDE`. They still reach the console. At run time, use Zephyr's `CONFIG_LOG_RUNTIME_FILTERING` on the backend `tracegale_logs` |
| **Buffer full** | The oldest go, and the server shows how many were lost |
| **Restart** | Records waiting are kept through a crash, a watchdog or a software reset, in RAM that a reset leaves alone, and sent after it under the boot they came from. A power cut loses them, and so does a chip or bootloader that clears RAM at a reset; the buffer then starts empty. `CONFIG_TRACEGALE_LOGS_KEEP=n` turns this off |
| **Text** | Cut at `CONFIG_TRACEGALE_LOGS_LINE_MAX`, and any byte that isn't printable ASCII becomes `?`. A hex dump sends only its length |
| **Time** | The device's uptime when the backend got the record. The server works out the time of day |
| **Repeats** | Each record has a number, so one sent twice is stored once |
| **How much** | Up to 8 messages at each check-in, so a device that never stops logging still gets its update |

| Option | Default | What it's for |
|---|---|---|
| `CONFIG_TRACEGALE_LOGS` | on, when the application has `CONFIG_LOG=y` | Sending logs |
| `CONFIG_TRACEGALE_LOGS_LEVEL` | 3, info | 1 error, 2 warning, 3 info, 4 debug |
| `CONFIG_TRACEGALE_LOGS_BUFFER_SIZE` | 2048 | Bytes of RAM for records waiting to be sent. Each takes its text and its module's name, plus about 24 bytes |
| `CONFIG_TRACEGALE_LOGS_LINE_MAX` | 128 | Longest text of a record, up to 255 |
| `CONFIG_TRACEGALE_LOGS_MESSAGES_PER_CHECK_IN` | 8 | Most log messages at each check-in |
| `CONFIG_TRACEGALE_LOGS_KEEP` | on | Keep records waiting through a restart |
| `CONFIG_TRACEGALE_LOGS_EXCLUDE` | empty | Log modules not to send, separated by spaces or commas |

### What logs cost

On `nrf52840dk/nrf52840` with `samples/connect`:

| Zephyr | Flash | RAM |
|---|---|---|
| v4.5 | 2,712 bytes | 2,109 bytes |
| v4.4 | 2,768 bytes | 2,109 bytes |
| v3.7 | 2,812 bytes | 2,109 bytes |

The RAM is the 2,048-byte buffer, `CONFIG_TRACEGALE_LOGS_BUFFER_SIZE`, and 61 bytes of state. Keeping records through a
restart costs about 400 bytes of flash; `CONFIG_TRACEGALE_LOGS_KEEP=n` saves them.

With `CONFIG_LOG_MODE_IMMEDIATE`, text is formatted where the record was logged, which can be an interrupt. Allow
`CONFIG_TRACEGALE_LOGS_LINE_MAX` plus about 100 bytes on that stack.

## Debugging
<!-- icon: lucide/wrench -->
<!-- summary: The shell commands, and how to trace one message to the server. -->

| Command | What it does |
|---|---|
| `tracegale status` | Versions, state, last error, reset reason, a waiting crash, the update, and the build ID |
| `tracegale metrics` | What the next report of metrics would hold, without sending it |
| `tracegale logs` | The log records waiting to be sent, and how many were dropped |
| `tracegale connect` | Attempts now, unless the application says its link is down |
| `tracegale checkin` | Attempts now, waits, and says how it went |
| `tracegale erase` | Forgets the server and credentials. Needs `CONFIG_TRACEGALE_SHELL_PROVISION=y` |

- **Every error** is in [Firmware error codes](errors.md).
- **The last message ID** is also in the server's records, so one ID traces a message from device to server.
- **A failure just after a start** is logged at info level, since it's most often the network still coming up. Later ones are warnings.
- **To decode a message offline,** use `tools/wire/tracegale_wire.py`.

## What it costs
<!-- icon: lucide/memory-stick -->
<!-- summary: Flash, RAM, stack, data and flash wear, measured, and how to use less. -->

### Flash and RAM

Added to `samples/connect` on `nrf52840dk/nrf52840`, which has networking but no TLS of its own. Crash reports, metrics and logs are
included. CI fails if a figure grows by more than 32 bytes, so growth is always a deliberate change.

<!-- tabs -->

#### HTTPS

| Zephyr | Flash | RAM |
|---|---|---|
| v4.5 | 119,908 bytes | 34,474 bytes |
| v4.4 | 117,576 bytes | 34,750 bytes |
| v3.7 | 116,440 bytes | 32,028 bytes |

#### MQTT

| Zephyr | Flash | RAM |
|---|---|---|
| v4.5 | 120,772 bytes | 34,160 bytes |
| v4.4 | 118,444 bytes | 34,436 bytes |
| v3.7 | 117,312 bytes | 31,714 bytes |

#### Updates, added to either

| Zephyr | Flash | RAM |
|---|---|---|
| v4.5 | 11,160 bytes | 1,021 bytes |
| v4.4 | 11,232 bytes | 1,021 bytes |
| v3.7 | 11,020 bytes | 1,013 bytes |

MCUboot and the second image slot cost more than this, and are the same with any update system.

#### The application already uses TLS

About **32 KB of flash and 16 KB of RAM** on v4.5 if it also looks up names (DNS), and 46 KB and 21 KB if it doesn't. Crash reports, metrics,
logs and the shell commands are included.

<!-- /tabs -->

> [!IMPORTANT]
> **Allow 12 to 16 KB of heap too,** while a connection is open. Mbed TLS takes it from the C library's heap, so it isn't in these
> figures.

<details>
<summary>Where does the flash go?</summary>

On v4.5, over HTTPS:

| Part | Share |
|---|---|
| Mbed TLS: X.509, ECDSA, ECDH, AES-GCM, SHA-256 and the TLS 1.2 handshake | 49% |
| Tracegale's own code, with crash reports, metrics, logs and the shell commands | 20% |
| Other Zephyr code: settings, coredumps, the shell and helpers | 15% |
| Network code: TLS sockets and TCP paths the sample didn't use | 9% |
| DNS resolver | 7% |

</details>

<details>
<summary>Where does the RAM go?</summary>

| Part | RAM |
|---|---|
| Tracegale's thread stack | 4 KB on Arm, 6 KB elsewhere |
| The crash store | 2 KB |
| Log records | 2 KB |
| The main stack, raised from 1 KB to 2 KB | 1 KB |
| The message buffer | 512 bytes, or 1,024 with updates |
| TLS socket state and network buffers | The rest |

</details>

### Data and flash wear

What a mobile operator would count: whole IP packets, both ways, TLS included. Measured with real firmware on an emulated board, over a link that
loses nothing.

| | HTTPS | MQTT |
|---|---|---|
| A check-in, with metrics and 3 log records | 4.9 KB | 5.6 KB |
| **A month of hourly check-ins** | **3.5 MB** | **4.1 MB** |
| A crash of 830 bytes: the restart, and the check-in that sends it | 8.5 KB | 9.3 KB |
| Enrollment and the first check-in, once | 9.1 KB | 10.8 KB |
| An update of 284 KB, in pieces of 1 KB | 489 KB | 486 KB |
| The same with `CONFIG_TRACEGALE_MAX_MESSAGE=4096` | 377 KB | Not measured |

A lossy link sends some of it again. A device that looks up the server's name adds a few hundred bytes to each check-in.

**To use less:** check in less often (`CONFIG_TRACEGALE_CHECKIN_INTERVAL_S`), since most of a check-in is opening the TLS connection. Send only warnings and
errors (`CONFIG_TRACEGALE_LOGS_LEVEL=2`). Download in larger pieces.

**Flash wear isn't a concern.** Outside the slot that an update goes to, Tracegale writes this much:

| | Written to settings storage |
|---|---|
| A normal check-in | **Nothing** |
| An update | 0.5 KB |
| Enrollment, once | 1.1 KB |
| A crash that couldn't be sent at once | The crash, until it has been |

[The report](../reports/2026-12-25-field-costs.md) has the details.

### Making it smaller

Measured on v4.5, 2026-12-25:

| Option | Flash saved | RAM saved |
|---|---|---|
| `CONFIG_TRACEGALE_SHELL=n` | 8,296 bytes | 11 bytes |
| `CONFIG_TRACEGALE_CRASH=n` | 5,472 bytes | 2,589 bytes |
| `CONFIG_TRACEGALE_LOGS=n` | 2,672 bytes | 2,125 bytes |
| `CONFIG_TRACEGALE_METRICS=n` | 2,104 bytes | 124 bytes |
| `CONFIG_TRACEGALE_CRASH_KEEP=n` | 744 bytes | 16 bytes |
| A smaller `CONFIG_TRACEGALE_CRASH_RAM_SIZE` | 0 | The same amount |

Planned, each to be measured first: sharing the application's own MQTT connection, trimming Mbed TLS further,
optional DNS, and TLS in more modems. Pre-shared keys would save about 38 KB, but nginx can't accept them, so certificates stay.

### Stack and small chips

Measured on emulators with Zephyr v4.5:

| | Arm Cortex-M3 | 32-bit RISC-V |
|---|---|---|
| Default `CONFIG_TRACEGALE_STACK_SIZE` | 4,096 bytes | 6,144 bytes |
| Used by a full TLS handshake | About 2,350 bytes | About 2,570 bytes |
| Used after a crash upload as well | About 2,800 bytes | About 3,000 bytes |

- **Check it on your board:** with `CONFIG_INIT_STACKS=y`, `tracegale status` shows **stack free**, and the "downloaded and intact" log
  line says the least that a download left.
- **During an update,** the same thread also erases flash, hashes the image and writes settings. One team measured about 1.4 KB on an
  nRF52840 whose modem does TLS. With TLS on the device, add the handshake's figure.
- **Main stack:** TLS needs more than Zephyr's 1,024 bytes at boot, so Tracegale raises the default to 2,048.

> [!IMPORTANT]
> **Plan on more than 64 KB of RAM.** `samples/connect/overlay-qemu.conf` connects with 64 KB, after trimming many of the application's
> own network buffers.
