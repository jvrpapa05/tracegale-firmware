# Tracegale without Zephyr

These files let the firmware's sources build for any system other than Zephyr. **[The guide](../../docs/firmware/without-zephyr.md)** has the
steps, and what each function has to do.

| Here | What it is |
|---|---|
| `tracegale_config.example.h` | Your choices, which Kconfig makes on Zephyr. Copy it as `tracegale_config.h` |
| `src/` | Every file to build. Each includes one of Tracegale's own from `firmware/src`, if your choices need it |
| `include/` | For those files only: Zephyr's names that they use, in terms of `tracegale/port.h` |
| `CMakeLists.txt` | The same as a CMake library, `tracegale` |
| `posix/` | An example port and device, for Linux with Mbed TLS |
| `check/` | Tries your port on the device, and says what's wrong with it |
| `test/` | The firmware's own tests without Zephyr, also on an emulated Cortex-M4. `scripts/ci/port-check.sh` runs them |

## Why it's made this way

Tracegale is written for Zephyr, and that code is what most devices run. So there's one source for all: no second core, and no layer
between Tracegale and Zephyr that only others need. `include/tg_names.h` gives the few names of Zephyr's that the shared files use a
meaning elsewhere. A port never sees them: it fills in [`tracegale/port.h`](../include/tracegale/port.h), which has nothing of Zephyr's but
the type of a timeout.

The same tests then hold for both. A change that breaks the code without Zephyr fails before it's released.
