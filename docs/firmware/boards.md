# Boards

Tracegale was built for every board Zephyr v4.5.1 supports, with `scripts/board-survey.sh`, from Tracegale commit `3f07144`, and those that failed once more from `071f428`, on 2026-12-28. Building isn't
running: a board listed as built compiles and links with Tracegale, and real hardware is tested separately (see
[README.md](README.md)). Report: [the second board survey](../reports/2026-12-28-board-survey.md).

Building misses what only shows when the firmware runs. On an ESP32-S2, which built, `tracegale status` faulted reading
the build ID, until 1.0.0-rc.3 moved it to where Espressif's chips can read flash; see
[the report](../reports/2026-11-23-developer-feedback.md). A RAM figure on an Espressif chip is its data and its code
in RAM together, which share the same memory; Wi-Fi then takes much of what's left, at run time.

## Summary

| | Built | No v1 network | Too small or filtered | Errors | Total |
|---|---|---|---|---|---|
| `CONFIG_TRACEGALE=y` on every board (`samples/hello`) | 1642 | - | 2 | 18 | 1662 |
| The whole stack on every board with a network interface, with its own link (`samples/connect`) | 123 | 55 | 18 | 72 | 268 |

No v1 network: the board's only network is Thread, IEEE 802.15.4 or a serial link, which Tracegale v1 doesn't use.
Most errors are boards without a secure random number source turned on upstream, which Tracegale refuses on purpose.

## Why some don't build

| Cause | `hello` | `connect` | Whose |
|---|---|---|---|
| No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK | 0 | 57 | No random number driver turned on upstream, so Tracegale refuses TLS that could be broken |
| Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 | 0 | 55 | The board or emulator |
| Too small for the whole stack | 2 | 18 | The board or emulator |
| Emulator: TLS needs CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y, as Tracegale's own tests set | 0 | 14 | An emulator, where only tests may use insecure random numbers |
| Its toolchain isn't installed for the survey (audio DSPs) | 12 | 0 | The survey's setup, not the board |
| Needs OpenSSL's headers on the host, for TF-A's fiptool | 2 | 0 | The survey's setup, not the board |
| Needs the LLVM toolchain | 1 | 1 | The survey's setup, not the board |
| Its TF-M build runs imgtool from another Python than the survey's | 1 | 0 | The survey's setup, not the board |
| Needs the sgdisk host tool | 1 | 0 | The survey's setup, not the board |
| The board's own files turn MCUboot on, but it has no MCUboot slots | 1 | 0 | Zephyr or MCUboot upstream |

## The whole stack, board by board

`samples/connect` with Tracegale's defaults: HTTPS, crash reports, metrics, logs and, where the board has MCUboot,
updates, built with the board's own link: Ethernet as it comes, Wi-Fi with `CONFIG_WIFI=y`, and a cellular modem
with `overlay-cellular.conf`. Sizes are the whole image, application and Zephyr included, from the linker; what Tracegale itself adds is in
[README.md](README.md), "What it costs". Boards without a `storage_partition` were built with settings off. A blank
size means the linker reported none: `native_sim` runs on the host, and a few multi-image boards report elsewhere.

| Vendor | Board | Link | Result | Flash | RAM |
|---|---|---|---|---|---|
| adafruit | `adafruit_feather_esp32c6/esp32c6/hpcore` | Wi-Fi | Built | 420,004 |  |
| adi | `adi_eval_adin1140d1z/max32690/m4` | Ethernet | Built, settings off | 280,232 | 119,216 |
| aithinker | `ai_m61_32s_kit@DEFAULT/bl618m05q2i` | Wi-Fi | Built | 316,244 | 81,228 |
| aithinker | `ai_m62_12f_kit/bl616c50q2i` | Wi-Fi | Built | 314,560 | 81,212 |
| aithinker | `ai_m64p_32s_kit/bl616cl4855` | Wi-Fi | Built | 311,288 | 80,796 |
| aithinker | `ai_wb2_12f_kit/bl602c00q2i` | Wi-Fi | Built | 311,500 | 76,044 |
| antmicro | `stm32h7_hdmi_board/stm32h747xx/m7` | Ethernet | Built | 282,024 | 76,380 |
| antmicro | `stm32h7_renode_reference_board/stm32h753xx` | Ethernet | Built | 281,360 | 76,380 |
| arduino | `arduino_opta/stm32h747xx/m7` | Ethernet | Built | 306,176 | 85,924 |
| arduino | `arduino_portenta_h7@1.0.0/stm32h747xx/m7` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| arduino | `arduino_portenta_h7@4.10.0/stm32h747xx/m7` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| arm | `mps2/an383` |  | Emulator: TLS needs CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y, as Tracegale's own tests set |  |  |
| arm | `mps2/an385` |  | Emulator: TLS needs CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y, as Tracegale's own tests set |  |  |
| armfly | `armfly_stm32h743xih6/stm32h743xx` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| atmel | `sam4e_xpro/sam4e16e` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| atmel | `sam_e70_xplained/same70q21` | Ethernet | Built, settings off | 256,016 | 74,652 |
| atmel | `sam_e70_xplained/same70q21b` | Ethernet | Built, settings off | 256,336 | 74,908 |
| atmel | `sam_v71_xult/samv71q21` | Ethernet | Built, settings off | 256,864 | 74,652 |
| atmel | `sam_v71_xult/samv71q21b` | Ethernet | Built, settings off | 257,188 | 74,908 |
| atmel | `same54_xpro/same54p20a` | Ethernet | Built | 260,696 | 74,396 |
| atmel | `samr21_xpro/samr21g18a` |  | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| bflb | `bl604e_iot_dvk/bl604e20q2i` | Wi-Fi | Built | 311,500 | 76,044 |
| bflb | `bl618g0/bl618m05q2i` | Wi-Fi | Built | 313,956 | 78,956 |
| contextualelectronics | `contextualelectronics_abc/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| digilent | `zedboard/xc7z020` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| emtrion | `emsbc_neon_cm7/stm32f769xx` | Ethernet | Built | 279,780 | 76,444 |
| enjoydigital | `litex_vexiiriscv/litex_vexiiriscv` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| enjoydigital | `litex_vexriscv/litex_vexriscv` | Ethernet | Built, settings off |  | 509,148 |
| espressif | `esp32_devkitc/esp32/procpu` | Wi-Fi | Built | 368,992 | 95,928 |
| espressif | `esp32_ethernet_kit/esp32/procpu` | Wi-Fi | Built | 450,848 | 119,280 |
| espressif | `esp32c3_devkitc/esp32c3` | Wi-Fi | Built | 354,324 | 181,808 |
| espressif | `esp32c3_devkitm/esp32c3` | Wi-Fi | Built | 354,324 | 181,808 |
| espressif | `esp32c3_rust/esp32c3` | Wi-Fi | Built | 356,068 | 186,368 |
| espressif | `esp32c5_devkitc/esp32c5/hpcore` | Wi-Fi | Built | 419,840 |  |
| espressif | `esp32c61_devkitc/esp32c61` | Wi-Fi | Built | 419,840 |  |
| espressif | `esp32c6_devkitc/esp32c6/hpcore` | Wi-Fi | Built | 419,396 |  |
| espressif | `esp32h2_devkitm/esp32h2` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| espressif | `esp32p4_function_ev_board/esp32p4/hpcore` | Wi-Fi | Built | 489,284 |  |
| espressif | `esp32p4x_function_ev_board/esp32p4/hpcore` | Wi-Fi | Built | 489,472 |  |
| espressif | `esp32s2_devkitc/esp32s2` | Wi-Fi | Built | 458,752 | 196,864 |
| espressif | `esp32s2_saola/esp32s2` | Wi-Fi | Built | 458,752 | 196,864 |
| espressif | `esp32s3_devkitc/esp32s3/procpu` | Wi-Fi | Built | 418,660 | 191,008 |
| espressif | `esp32s3_eye/esp32s3/procpu` | Wi-Fi | Built | 422,308 | 202,828 |
| espressif | `esp8684_devkitm/esp32c2` | Wi-Fi | Built | 354,100 | 180,096 |
| espressif | `esp_threadbr/esp32s3/procpu/ethernet` | Ethernet | Built | 420,772 | 206,932 |
| espressif | `esp_wrover_kit/esp32/procpu` | Wi-Fi | Built | 369,200 | 95,944 |
| ezurio | `bl654_sensor_board/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| ezurio | `bl654_usb/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| ezurio | `bl654_usb/nrf52840/bare` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| ezurio | `mg100/nrf52840` | Cellular | Built | 284,964 | 78,840 |
| ezurio | `pinnacle_100_dvk/nrf52840` | Cellular | Built | 285,184 | 80,056 |
| firefly | `roc_rk3588_pc/rk3588` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| firefly | `roc_rk3588_pc/rk3588/smp` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| fobe | `quill_nrf52840_mesh/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| gaisler | `generic_leon3/leon3` |  | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| gaisler | `gr716a_mini/gr716a` |  | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| heimann | `htpa_eval/same70q20b` | Ethernet | Built, settings off | 253,968 | 74,780 |
| heimann | `htpa_eval/same70q21` | Ethernet | Built, settings off | 253,644 | 74,524 |
| heimann | `htpa_eval/same70q21b` | Ethernet | Built, settings off | 253,968 | 74,780 |
| heltec | `heltec_t114_v2/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| heltec | `heltec_t114_v2/nrf52840/uf2` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| infineon | `xmc45_relax_kit/xmc4500` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| infineon | `xmc47_relax_kit/xmc4700` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| kincony | `kincony_kc868_a8/esp32/procpu` | Ethernet | Built | 437,088 | 98,760 |
| m5stack | `m5stack_nanoc6/esp32c6/hpcore` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| m5stack | `m5stack_unitc6l/esp32c6/hpcore` | Wi-Fi | Built | 420,612 |  |
| makerfabs | `matouch_mtro128g/esp32s3/procpu` | Wi-Fi | Built | 418,804 | 190,972 |
| microchip | `pic32cx_sg41_cult/pic32cx1025sg41128` | Ethernet | Built | 270,188 | 75,472 |
| microchip | `pic32cx_sg61_cult/pic32cx1025sg61128` | Ethernet | Built | 270,188 | 75,472 |
| microchip | `sam_e54_xpro/atsame54p20a` | Ethernet | Built | 271,200 | 76,380 |
| muselab | `nano_ch32v317/ch32v317` | Ethernet | Too small for the whole stack |  |  |
| muselab | `nano_ch32v317/ch32v317/ram_128k` | Ethernet | Built, settings off | 298,340 | 89,260 |
| muselab | `nano_ch32v317/ch32v317/ram_192k` | Ethernet | Built, settings off | 298,340 | 89,260 |
| muselab | `nano_ch32v317/ch32v317/ram_64k` | Ethernet | Too small for the whole stack |  |  |
| muselab | `nano_ch32v317/ch32v317/ram_96k` | Ethernet | Built, settings off | 298,340 | 89,260 |
| native | `native_sim/native` | Ethernet | Built |  |  |
| native | `native_sim/native/64` | Ethernet | Built |  |  |
| nordic | `nrf21540dk/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nordic | `nrf52833dk/nrf52820` |  | Too small for the whole stack |  |  |
| nordic | `nrf52833dk/nrf52833` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nordic | `nrf52840dk/nrf52811` |  | Too small for the whole stack |  |  |
| nordic | `nrf52840dk/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nordic | `nrf52840dongle/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nordic | `nrf52840dongle/nrf52840/bare` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nordic | `nrf5340dk/nrf5340/cpuapp` |  | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nordic | `nrf5340dk/nrf5340/cpuapp/ns` |  | Too small for the whole stack |  |  |
| nordic | `nrf7002dk/nrf5340/cpuapp` | Wi-Fi | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nordic | `nrf7002dk/nrf5340/cpuapp/nrf7001` |  | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nordic | `nrf9131ek/nrf9131/ns` | Cellular | Too small for the whole stack |  |  |
| nordic | `nrf9151dk/nrf9151/ns` | Cellular | Too small for the whole stack |  |  |
| nordic | `nrf9160dk@0.14.0/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nordic | `nrf9160dk@0.14.0/nrf9160/ns` | Cellular | Too small for the whole stack |  |  |
| nordic | `nrf9160dk@0.7.0/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nordic | `nrf9160dk@0.7.0/nrf9160/ns` | Cellular | Too small for the whole stack |  |  |
| nordic | `nrf9161dk@0.7.0/nrf9161/ns` | Cellular | Too small for the whole stack |  |  |
| nordic | `nrf9161dk@0.9.0/nrf9161/ns` | Cellular | Too small for the whole stack |  |  |
| nordic | `nrf93m1dk@0.4.0/nrf54l15/cpuapp` | Cellular | Built | 281,928 | 66,688 |
| nordic | `nrf93m1dk@0.4.0/nrf54l15/cpuapp/ns` | Cellular | Built | 249,564 | 56,216 |
| nordic | `thingy53/nrf5340/cpuapp` |  | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nordic | `thingy53/nrf5340/cpuapp/ns` |  | Too small for the whole stack |  |  |
| nucode | `nucode_nu40/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nucode | `nucode_nu40/nrf52840/bare` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nuvoton | `numaker_m55m1/m55m1xxx` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nuvoton | `numaker_pfm_m467/m467` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `frdm_imxrt1186/mimxrt1186/cm33` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `frdm_imxrt1186/mimxrt1186/cm7/extmem` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `frdm_k64f/mk64f12` | Ethernet | Built | 264,568 | 89,692 |
| nxp | `frdm_mcxa577/mcxa577` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `frdm_mcxa577/mcxa577/t1s` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `frdm_mcxe31b@default/mcxe31b` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `frdm_mcxe31b@w25q64/mcxe31b` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `frdm_mcxn947/mcxn947/cpu0` | Ethernet | Built | 522,216 | 80,168 |
| nxp | `frdm_mcxw70/mcxw70ac` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nxp | `frdm_mcxw71/mcxw716c` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nxp | `frdm_mcxw72/mcxw727c` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nxp | `frdm_rw612/rw612` | Ethernet | Built | 523,796 | 105,824 |
| nxp | `imx943_evk/mimx94398/a55` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `imx943_evk/mimx94398/a55/smp` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `imx943_evk/mimx94398/m33` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `imx943_evk/mimx94398/m33/ddr` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `imx95_evk/mimx9596/a55` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `imx95_evk/mimx9596/m7` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `imx95_evk/mimx9596/m7/ddr` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `imx95_evk/mimx9596/m7/flash` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `imx95_evk_15x15/mimx9596/m7` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `mcx_n9xx_evk/mcxn947/cpu0` | Ethernet | Built | 521,596 | 80,048 |
| nxp | `mcxw72_evk/mcxw727c` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nxp | `mimxrt1020_evk/mimxrt1021` | Ethernet | Built | 289,632 | 91,036 |
| nxp | `mimxrt1024_evk/mimxrt1024` | Ethernet | Built | 289,624 | 91,036 |
| nxp | `mimxrt1040_evk/mimxrt1042` | Ethernet | Built | 293,892 | 91,100 |
| nxp | `mimxrt1050_evk/mimxrt1052/hyperflash` | Ethernet | Built | 288,036 | 91,100 |
| nxp | `mimxrt1050_evk/mimxrt1052/qspi` | Ethernet | Built | 290,984 | 91,036 |
| nxp | `mimxrt1060_evk@A/mimxrt1062/qspi` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nxp | `mimxrt1060_evk@B/mimxrt1062/qspi` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nxp | `mimxrt1060_evk@C/mimxrt1062/hyperflash` | Ethernet | Built | 290,276 | 91,164 |
| nxp | `mimxrt1060_evk@C/mimxrt1062/qspi` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nxp | `mimxrt1062_fmurt6/mimxrt1062` | Ethernet | Built | 291,152 | 91,484 |
| nxp | `mimxrt1064_evk/mimxrt1064` | Ethernet | Built | 295,408 | 91,356 |
| nxp | `mimxrt1160_evk/mimxrt1166/cm7` | Ethernet | Built | 302,600 | 93,084 |
| nxp | `mimxrt1170_evk@A/mimxrt1176/cm7` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nxp | `mimxrt1170_evk@B/mimxrt1176/cm7` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| nxp | `mimxrt1180_evk/mimxrt1189/cm33` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `mr_canhubk3/s32k344` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `mr_canhubk3/s32k344/mcuboot` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `mr_mcxn_t1/mcxn947/cpu0` | Ethernet | Built, settings off | 502,508 | 78,784 |
| nxp | `rd_rw612_bga/rw612` | Ethernet | Built | 506,872 | 81,512 |
| nxp | `rd_rw612_bga/rw612/ethernet` | Ethernet | Built | 523,816 | 105,888 |
| nxp | `s32z2xxdc2@B/s32z270/rtu0` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `s32z2xxdc2@B/s32z270/rtu1` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `s32z2xxdc2@D/s32z270/rtu0` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `s32z2xxdc2@D/s32z270/rtu1` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| nxp | `vmu_rt1170/mimxrt1176/cm7` | Ethernet | Built | 300,884 | 93,404 |
| olimex | `esp32p4_pc/esp32p4/hpcore` | Ethernet | Built | 489,364 |  |
| olimex | `olimex_stm32_e407/stm32f407xx` | Ethernet | Built, settings off | 242,704 | 65,932 |
| others | `esp32h2_supermini/esp32h2` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| others | `jz_f407vet6/stm32f407xx` | Ethernet | Built, settings off | 248,216 | 66,124 |
| others | `promicro_nrf52840/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| others | `promicro_nrf52840/nrf52840/uf2` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| panasonic | `pan1770_evb/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| panasonic | `pan1780_evb/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| panasonic | `pan1783_evb/nrf5340/cpuapp` |  | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| panasonic | `pan1783a_evb/nrf5340/cpuapp` |  | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| panasonic | `pan1783a_pa_evb/nrf5340/cpuapp` |  | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| phytec | `phyboard_atlas/mimxrt1176/cm7` | Ethernet | Built | 307,636 | 107,676 |
| pine64 | `pinecone/bl602c20q2i` | Wi-Fi | Built | 311,496 | 76,044 |
| pjrc | `teensy41/mimxrt1062` | Ethernet | Built, settings off | 285,396 | 91,036 |
| qemu | `qemu_cortex_a9/xc7z007s` | Ethernet | Emulator: TLS needs CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y, as Tracegale's own tests set |  |  |
| qemu | `qemu_cortex_m3/ti_lm3s6965` |  | Emulator: TLS needs CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y, as Tracegale's own tests set |  |  |
| qemu | `qemu_leon3/leon3` |  | Emulator: TLS needs CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y, as Tracegale's own tests set |  |  |
| qemu | `qemu_riscv32/qemu_virt_riscv32` | Ethernet | Emulator: TLS needs CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y, as Tracegale's own tests set |  |  |
| qemu | `qemu_riscv32/qemu_virt_riscv32/aia-direct` |  | Emulator: TLS needs CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y, as Tracegale's own tests set |  |  |
| qemu | `qemu_riscv32/qemu_virt_riscv32/aia-direct/smp` |  | Emulator: TLS needs CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y, as Tracegale's own tests set |  |  |
| qemu | `qemu_riscv32/qemu_virt_riscv32/aia-imsic` |  | Emulator: TLS needs CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y, as Tracegale's own tests set |  |  |
| qemu | `qemu_riscv32/qemu_virt_riscv32/aia-imsic/smp` |  | Emulator: TLS needs CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y, as Tracegale's own tests set |  |  |
| qemu | `qemu_riscv32/qemu_virt_riscv32/smp` |  | Emulator: TLS needs CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y, as Tracegale's own tests set |  |  |
| qemu | `qemu_riscv32e/qemu_virt_riscv32e` | Ethernet | Needs the LLVM toolchain |  |  |
| qemu | `qemu_riscv64/qemu_virt_riscv64` | Ethernet | Emulator: TLS needs CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y, as Tracegale's own tests set |  |  |
| qemu | `qemu_riscv64/qemu_virt_riscv64/smp` |  | Emulator: TLS needs CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y, as Tracegale's own tests set |  |  |
| qemu | `qemu_x86/atom` |  | Emulator: TLS needs CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y, as Tracegale's own tests set |  |  |
| qorvo | `decawave_dwm3001cdk/nrf52833` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| rakwireless | `rak4631/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| raytac | `raytac_an7002q_db/nrf5340/cpuapp` |  | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| raytac | `raytac_mdbt50q_cx_40_dongle/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| raytac | `raytac_mdbt50q_db_33/nrf52833` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| raytac | `raytac_mdbt50q_db_40/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| raytac | `raytac_mdbt53_db_40/nrf5340/cpuapp` |  | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| raytac | `raytac_mdbt53_db_40/nrf5340/cpuapp/ns` |  | Too small for the whole stack |  |  |
| raytac | `raytac_mdbt53v_db_40/nrf5340/cpuapp` |  | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| raytac | `raytac_mdbt53v_db_40/nrf5340/cpuapp/ns` |  | Too small for the whole stack |  |  |
| renesas | `ek_ra8d2/r7ka8d2kflcac/cm85` | Ethernet | Built | 288,192 | 118,000 |
| renesas | `ek_ra8m2/r7ka8m2jflcac/cm85` | Ethernet | Built | 289,352 | 118,632 |
| renesas | `ek_ra8p1/r7ka8p1kflcac/cm85` | Ethernet | Built | 287,704 | 118,208 |
| renesas | `ek_ra8t2/r7ka8t2lflcac/cm85` | Ethernet | Built | 290,940 | 159,192 |
| renesas | `mck_ra8t2/r7ka8t2lflcac/cm85` | Ethernet | Built | 286,500 | 157,192 |
| ruiside | `art_pi/stm32h750xx` | Ethernet | Too small for the whole stack |  |  |
| ruiside | `ra8p1_titan/r7ka8p1kflcac/cm85` | Ethernet | Built | 291,960 | 159,376 |
| ruiside | `ra8p1_titan_mini/r7ka8p1kflcac/cm85` | Ethernet | Built | 288,532 | 118,560 |
| seeed | `reterminal_e1001/esp32s3/procpu` | Wi-Fi | Built | 418,660 | 191,008 |
| seeed | `reterminal_e1003/esp32s3/procpu` | Wi-Fi | Built | 418,660 | 191,008 |
| seeed | `xiao_ble/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| seeed | `xiao_ble/nrf52840/sense` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| seeed | `xiao_esp32c5/esp32c5/hpcore` | Wi-Fi | Built | 419,968 |  |
| seeed | `xiao_esp32c6/esp32c6/hpcore` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| segger | `ip_k66f/mk66f18` | Ethernet | Built | 248,264 | 86,364 |
| silabs | `sixg301_rb4407a/simg301m104lil` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| silabs | `slstk3701a/efm32gg11b820f2048gl192` | Ethernet | Built | 262,120 | 82,056 |
| silabs | `slwrb4321a/efm32gg11b820f2048gm64` | Ethernet | Built | 260,344 | 81,936 |
| silabs | `xg21_rb4195b/efr32mg21b010f1024im32` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| silabs | `xg21_rb4196b/efr32mg21b020f1024im32` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| silabs | `xg24_rb4186c/efr32mg24b210f1536im48` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| silabs | `xg24_rb4187c/efr32mg24b220f1536im48` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| silabs | `xg24_rb4188a/efr32mg24b220f1536im48` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| sipeed | `maix_m0s_dock/bl616c50q2i` | Wi-Fi | Built | 314,560 | 81,212 |
| st | `nucleo_c5a3zg/stm32c5a3xx` | Ethernet | Built | 271,520 | 125,964 |
| st | `nucleo_f207zg/stm32f207xx` | Ethernet | Built, settings off | 256,448 | 87,964 |
| st | `nucleo_f429zi/stm32f429xx` | Ethernet | Built, settings off | 259,344 | 88,348 |
| st | `nucleo_f439zi/stm32f439xx` | Ethernet | Built, settings off | 259,344 | 88,348 |
| st | `nucleo_f746zg/stm32f746xx` | Ethernet | Built | 268,692 | 75,996 |
| st | `nucleo_f756zg/stm32f756xx` | Ethernet | Built, settings off | 260,552 | 75,804 |
| st | `nucleo_f767zi/stm32f767xx` | Ethernet | Built | 268,224 | 75,932 |
| st | `nucleo_h563zi/stm32h563xx` | Ethernet | Built | 270,936 | 87,580 |
| st | `nucleo_h723zg/stm32h723xx` | Ethernet | Built, settings off | 265,928 | 75,868 |
| st | `nucleo_h743zi/stm32h743xx` | Ethernet | Built, settings off | 266,000 | 75,868 |
| st | `nucleo_h745zi_q/stm32h745xx/m4` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| st | `nucleo_h745zi_q/stm32h745xx/m7` | Ethernet | Built, settings off | 266,208 | 75,868 |
| st | `nucleo_h753zi/stm32h753xx` | Ethernet | Built | 273,568 | 75,996 |
| st | `nucleo_h755zi_q/stm32h755xx/m4` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| st | `nucleo_h755zi_q/stm32h755xx/m7` | Ethernet | Built, settings off | 266,344 | 75,868 |
| st | `nucleo_h7s3l8/stm32h7s3xx` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| st | `nucleo_h7s3l8/stm32h7s3xx/ext_flash_app` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| st | `nucleo_n657x0_q/stm32n657xx/sb` | Ethernet | Built |  | 375,676 |
| st | `stm32_micrium/stm32f107xc` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| st | `stm32f746g_disco/stm32f746xx` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| st | `stm32f7508_dk/stm32f750xx` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| st | `stm32f769i_disco/stm32f769xx` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| st | `stm32h573i_dk/stm32h573xx` | Ethernet | Built | 284,664 | 88,500 |
| st | `stm32h573i_dk/stm32h573xx/ext_flash_app` | Ethernet | Built | 286,188 | 88,500 |
| st | `stm32h573i_dk/stm32h573xx/ns` | Ethernet | Built | 255,244 | 77,960 |
| st | `stm32h5f5j_dk/stm32h5f5xx` | Ethernet | Built | 286,504 | 89,180 |
| st | `stm32h735g_disco/stm32h735xx` | Ethernet | Built, settings off | 279,340 | 76,572 |
| st | `stm32h745i_disco/stm32h745xx/m7` | Ethernet | Built | 280,608 | 76,188 |
| st | `stm32h747i_disco/stm32h747xx/m7` | Ethernet | Built | 280,192 | 76,188 |
| st | `stm32h757i_eval/stm32h757xx/m7` | Ethernet | Built | 280,152 | 76,188 |
| st | `stm32h7s78_dk/stm32h7s7xx` | Ethernet | Too small for the whole stack |  |  |
| st | `stm32h7s78_dk/stm32h7s7xx/ext_flash_app` | Ethernet | Built | 311,160 | 110,684 |
| st | `stm32mp135f_dk/stm32mp135fxx` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| st | `stm32n6570_dk/stm32n657xx/sb` | Ethernet | Built |  | 377,452 |
| telink | `tlsr9518adk80d/tlsr9518` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| ti | `cc1352p7_lp/cc1352p7` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| ti | `cc3220sf_launchxl/cc3220sf` | Wi-Fi | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| ti | `cc3235sf_launchxl/cc3235sf` | Wi-Fi | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |
| u-blox | `ubx_bmd340eval/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| u-blox | `ubx_bmd345eval/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| u-blox | `ubx_bmd380eval/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| u-blox | `ubx_evk_iris_w1@fidelix/rw612/ethernet` | Ethernet | Built | 523,596 | 105,384 |
| u-blox | `ubx_evkninab3/nrf52840` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| udoo | `udoo_key/esp32/procpu` | Wi-Fi | Built | 368,992 | 95,928 |
| vicharak | `shrike_fi/esp32s3/procpu` | Wi-Fi | Built | 418,692 | 191,120 |
| waveshare | `esp32p4_wifi6_dev_kit/esp32p4/hpcore` | Wi-Fi | Built | 489,472 |  |
| waveshare | `waveshare_esp32p4_eth/esp32p4/hpcore` | Ethernet | Built | 489,220 |  |
| wch | `ch32v307v_evt_r1/ch32v307` | Ethernet | Too small for the whole stack |  |  |
| wch | `ch32v307v_evt_r1/ch32v307/ram_128k` | Ethernet | Built, settings off | 298,360 | 89,260 |
| wch | `ch32v307v_evt_r1/ch32v307/ram_192k` | Ethernet | Built, settings off | 298,360 | 89,260 |
| wch | `ch32v307v_evt_r1/ch32v307/ram_64k` | Ethernet | Too small for the whole stack |  |  |
| wch | `ch32v307v_evt_r1/ch32v307/ram_96k` | Ethernet | Built, settings off | 298,360 | 89,260 |
| weact | `weact_esp32c6_mini/esp32c6/hpcore` |  | Its only network isn't Ethernet, Wi-Fi or cellular (Thread, IEEE 802.15.4 or a serial link), so it can't reach the server in v1 |  |  |
| witte | `linum/stm32h753xx` | Ethernet | Built | 275,396 | 76,252 |
| wiznet | `w6300_evb_pico2/rp2350a/m33_0` | Ethernet | No secure random numbers in upstream Zephyr: enable the chip's generator, or use the vendor's SDK |  |  |

## `CONFIG_TRACEGALE=y` on every other board

Of the 1662 board configurations, 1642 built `samples/hello`. Those that didn't are:

| Vendor | Board | Cause |
|---|---|---|
| arm | `fvp_base_revc_2xaem/v8a/smp/ns` | Needs OpenSSL's headers on the host, for TF-A's fiptool |
| arm | `fvp_base_revc_2xaem/v9a/smp/ns` | Needs OpenSSL's headers on the host, for TF-A's fiptool |
| arm | `fvp_corstone1000/a320` | Needs the sgdisk host tool |
| holyiot | `holyiot_yj16019/nrf52832` | Too small for the whole stack |
| infineon | `kit_pse84_ai/pse846gps2dbzc4a/m33/ns` | The board's own files turn MCUboot on, but it has no MCUboot slots |
| intel | `intel_adsp/ace15_mtpm` | Its toolchain isn't installed for the survey (audio DSPs) |
| intel | `intel_adsp/ace15_mtpm/sim` | Its toolchain isn't installed for the survey (audio DSPs) |
| intel | `intel_adsp/ace20_lnl` | Its toolchain isn't installed for the survey (audio DSPs) |
| intel | `intel_adsp/ace20_lnl/sim` | Its toolchain isn't installed for the survey (audio DSPs) |
| intel | `intel_adsp/ace30/ptl` | Its toolchain isn't installed for the survey (audio DSPs) |
| intel | `intel_adsp/ace30/ptl/sim` | Its toolchain isn't installed for the survey (audio DSPs) |
| intel | `intel_adsp/ace30/wcl` | Its toolchain isn't installed for the survey (audio DSPs) |
| intel | `intel_adsp/ace30/wcl/sim` | Its toolchain isn't installed for the survey (audio DSPs) |
| intel | `intel_adsp/cavs25` | Its toolchain isn't installed for the survey (audio DSPs) |
| intel | `intel_adsp/cavs25/tgph` | Its toolchain isn't installed for the survey (audio DSPs) |
| nxp | `imx8mp_evk/mimx8ml8/adsp` | Its toolchain isn't installed for the survey (audio DSPs) |
| qemu | `qemu_riscv32e/qemu_virt_riscv32e` | Needs the LLVM toolchain |
| qemu | `qemu_xtensa/sample_controller32/mpu` | Its toolchain isn't installed for the survey (audio DSPs) |
| seeed | `xiao_nrf54lm20b/nrf54lm20b/cpuapp` | Too small for the whole stack |
| st | `b_u585i_iot02a/stm32u585xx/ns` | Its TF-M build runs imgtool from another Python than the survey's |

Every board, with its result, is in [boards.csv](../reports/data/2026-12-28-board-survey/boards.csv).
