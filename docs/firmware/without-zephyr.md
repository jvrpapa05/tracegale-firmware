# Tracegale without Zephyr
<!-- icon: lucide/blocks -->
<!-- summary: Run the same firmware code on another RTOS, or on none, by filling in one header. -->

Tracegale is made for [Zephyr](README.md), where one line turns it on. The same source files also build for any other system: another
RTOS, no operating system at all, or Linux. You write the few functions they need, which is called a port.

```mermaid
flowchart TB
    A["Your application's loop"] -- "tracegale_run_engine()" --> C["Tracegale<br/>the same files as on Zephyr"]
    C -- "tracegale/port.h" --> P["Your port"]
    P --> T["Clock, log,<br/>restart"]
    P --> S["Storage"]
    P --> N["TLS connection"]
    P --> F["Update slot and<br/>bootloader"]
```

| | On Zephyr | Without it |
|---|---|---|
| **Turning it on** | One line of Kconfig | A header with your choices, and your port |
| **Running it** | A thread of its own, or your loop | Your loop |
| **The connection** | Zephyr's TLS sockets, or your own | Your TLS library. There's an example for Mbed TLS |
| **Updates** | It finds MCUboot by itself | You give it the slots, and a bootloader with MCUboot's rules |
| **Crash reports** | Zephyr writes them | You write them, in Zephyr's coredump format |
| **Metrics, logs, enrollment, events** | Included | Included |
| **Shell commands** | Included | None |

## What it needs

- **A compiler for C11:** GCC or Clang.
- **A TLS library** that does TLS 1.2 or later with a client certificate, such as Mbed TLS 3.6 or 4.
- **Storage** for about 2 KB that survives a power cut.
- **Start-up code that runs constructors** before `main()`, as C++ needs too. Most vendors' start-up files do, with
  `__libc_init_array()`. Tracegale logs an error if yours doesn't.

Tracegale itself takes this much on a Cortex-M4, with GCC 14 and `-Os`. The TLS library comes on top, and is usually larger:

| | Flash | RAM |
|---|---|---|
| Check-ins, metrics and logs over HTTPS | 14 KB | 6.7 KB |
| With updates | 23 KB | 7.9 KB |
| With updates and crash reports | 25 KB | 7.9 KB |

Of the RAM, 3 KB holds the credentials and 2 KB the logs waiting to be sent. Both sizes are in your header.

## Try it on your computer

The example is a device that's a Linux program. It needs CMake and a C compiler.

1. Get the code, and Mbed TLS:

```sh
git clone https://github.com/jvrpapa05/tracegale-firmware
git clone --recurse-submodules --branch v3.6.8 https://github.com/Mbed-TLS/mbedtls
```

2. In the web app, under **Enrollment keys**, add a key. Save its build file, `tracegale.conf`, beside the two folders, and copy its token.
3. Build it with that file:

```sh
cmake -S tracegale-firmware/firmware/port/posix -B build -DMBEDTLS_DIR=$PWD/mbedtls -DTRACEGALE_CONF=$PWD/tracegale.conf
cmake --build build
```

4. Run it with the token, and a folder for its storage:

```sh
mkdir state
TRACEGALE_PORT_FOLDER=state TRACEGALE_ENROLL_TOKEN=<token> build/device
```

> [!TIP]
> **It worked if** the web app shows a new device whose hardware is `linux`. Its **Metrics** and **Logs** tabs fill within a few check-ins.

Add `-DMQTT=ON` in step 3 for MQTT in place of HTTPS.

## Add it to your project

1. **Copy [`tracegale_config.example.h`](../../firmware/port/tracegale_config.example.h)** into a folder of your own as
   `tracegale_config.h`. Give your version and hardware name, and choose what the device does.
2. **Build it:**

<!-- tabs -->

#### CMake

```cmake
set(TRACEGALE_CONFIG_DIR ${CMAKE_CURRENT_SOURCE_DIR}/config)  # has your tracegale_config.h
add_subdirectory(tracegale-firmware/firmware/port)
target_link_libraries(my_application PRIVATE tracegale)
```

#### Anything else

Add every file in `firmware/port/src` to your project, and these to its include paths:

- `firmware/include`
- `firmware/port/include`
- the folder with your `tracegale_config.h`

Add the files themselves, not a library made of them: a linker leaves parts of a library out that nothing refers to, and metrics
only register themselves.

<!-- /tabs -->

3. **Write your port:** [the functions below](#the-functions-to-write). Start from [`port_posix.c`](../../firmware/port/posix/port_posix.c) and
   [`tls_mbedtls.c`](../../firmware/port/posix/tls_mbedtls.c).
4. **Call Tracegale from your loop.** Each call takes one short step, and says how long it can wait for the next:

```c
#include <tracegale/tracegale.h>

for (;;) {
	uint32_t wait = tracegale_run_engine(); /* in milliseconds */

	my_application();
	my_sleep_ms(wait < 100 ? wait : 100);
}
```

5. **Give the device its credentials,** once, with [an enrollment key](#enrollment) or [from code](README.md#from-code).

From here on, [the firmware guide](README.md) applies: the same functions, metrics and events, with the same names.

## The functions to write

[`tracegale/port.h`](../../firmware/include/tracegale/port.h) says what each one does.

| For | Functions | Get this right |
|---|---|---|
| **Everything** | `tg_port_uptime_ms()`, `tg_port_sleep_ms()`, `tg_port_random()`, `tg_port_critical_begin()` and `_end()`, `tg_port_log()`, `tg_port_restart()`, `tg_port_reset_reason()`, `tg_port_build_id()` | The clock has 64 bits, and never goes back |
| **Storage** | `tg_port_storage_write()`, `_read()`, `_delete()` | A power cut leaves the old value or the new one, nothing in between. It holds the device's private key |
| **HTTPS or MQTT** | `tg_port_tls_open()`, `_send()`, `_receive()`, `_close()` | Always verify the server: its certificate's chain, and its name |
| **Updates** | `tg_port_slot_...()`, `tg_port_install_request()`, `tg_port_confirmed()`, `tg_port_confirm()` | The bootloader checks signatures, and brings the previous image back unless the new one is confirmed. An image that was never on trial, such as the first, counts as confirmed |
| **Crash reports** | `tg_port_crash_...()` | Zephyr's coredump format, with 8 random bytes at the end |
| **Enrollment** | `tg_port_device_id()` | It differs on each device, and never changes |
| **Several threads** | `tg_port_mutex_lock()` and `_unlock()`, `tg_port_thread()` | The thread that has a mutex can lock it again |

Leave out what your header has turned off. With several threads calling Tracegale, set `TRACEGALE_PORT_THREADS` to 1 there. Metrics can be set
from an interrupt either way.

## Enrollment

The key's build file is written for Zephyr. In CMake, this line after `add_subdirectory()` makes a header of it:

```cmake
tracegale_header_from_conf(${CMAKE_CURRENT_SOURCE_DIR}/tracegale.conf ${TRACEGALE_CONFIG_DIR}/tracegale_enroll.h)
```

Without CMake, this does the same:

```sh
sed -n 's/^\(CONFIG_[A-Z0-9_]*\)=y$/#define \1 1/p; t; s/^\(CONFIG_[A-Z0-9_]*\)=\(.*\)$/#define \1 \2/p' tracegale.conf > tracegale_enroll.h
```

Then take the comment marks off `#include "tracegale_enroll.h"` in your `tracegale_config.h`. Give the device its token with
`tracegale_enroll()`, or build it in as `CONFIG_TRACEGALE_ENROLL_TOKEN`. The device makes its key with PSA Crypto, which Mbed TLS has.

## Check your port

1. **Try every function on the device.** Add [`tg_port_check.c`](../../firmware/port/check/tg_port_check.c) to a build for testing, and call
   `tg_port_check()`. It logs what's wrong, and returns how many checks failed. Run it twice, with a power cut in between.
2. **Try the connection.** Define `CONFIG_TRACEGALE_LINK_CHECK`, give the device its credentials for a server that's running, and call
   `tracegale_check_link()`. It [tries every byte value, the largest message and a wrong CA](README.md#check-your-connection), among others.
3. **Let someone else answer.** Start [the test server](../protocol/README.md#check-your-own-device-code) with `--impostor name`. The device must
   refuse it with [error 4](errors.md), and send nothing.
4. **Update it,** and cut the power at different moments: while it downloads, installs, and tries the new image.

## What has been tested

Each release runs the firmware's own tests for this code three ways: on Linux with GCC and Clang, looking for wrong memory accesses,
and on an emulated Cortex-M4 with no operating system. The example then enrolls and checks in with a real Tracegale server, over HTTPS and
MQTT, with Mbed TLS.

> [!NOTE]
> **No port to a real microcontroller comes with Tracegale yet.** On Zephyr, it's tested on many more versions and boards. If yours has it,
> that's less work, and more is proven.
