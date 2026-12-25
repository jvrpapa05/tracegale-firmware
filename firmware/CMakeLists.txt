# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0

if(CONFIG_TRACEGALE)
  zephyr_include_directories(include)

  zephyr_library()
  zephyr_library_sources(src/version.c)
  zephyr_library_sources_ifdef(CONFIG_TRACEGALE_CORE src/ack.c src/core.c src/der.c src/event.c src/store.c src/wire.c)
  # Connections whose calls wait, each a tg_transport, used through the contract of the ones that don't.
  if(CONFIG_TRACEGALE_TRANSPORT_CUSTOM OR CONFIG_TRACEGALE_MQTT_CLIENT_ZEPHYR)
    zephyr_library_sources(src/link_v1.c)
    zephyr_library_compile_definitions(TG_LINK_V1)
  endif()
  if(CONFIG_TRACEGALE_CORE)
    # The services the core runs on each check-in's connection are collected by the linker. Their numbers give the order.
    zephyr_linker_sources(SECTIONS service.ld)
    zephyr_iterable_section(NAME tg_service KVMA RAM_REGION GROUP RODATA_REGION SUBALIGN ${CONFIG_LINKER_ITERABLE_SUBALIGN})
  endif()
  # core.c reports the application's version from this generated header, so it must exist first.
  if(TARGET app_version_h)
    add_dependencies(${ZEPHYR_CURRENT_LIBRARY} app_version_h)
  endif()
  zephyr_library_sources_ifdef(CONFIG_TRACEGALE_LINK_CHECK src/link_check.c)
  zephyr_library_sources_ifdef(CONFIG_TRACEGALE_RESET_REASON src/reset.c)
  zephyr_library_sources_ifdef(CONFIG_TRACEGALE_SHELL src/shell.c)
  zephyr_library_sources_ifdef(CONFIG_TRACEGALE_TRANSPORT_HTTPS src/transport_https.c)
  zephyr_library_sources_ifdef(CONFIG_TRACEGALE_ENROLL src/enroll.c)
  # Commit loads the credentials with Mbed TLS where it's the TLS library: not where a modem does TLS.
  if(CONFIG_TRACEGALE_TLS AND NOT CONFIG_TRACEGALE_MODEM_SOCKETS)
    zephyr_library_sources(src/cred_check.c)
    zephyr_library_compile_definitions(TG_CRED_CHECK_TLS)
    if(CONFIG_MBEDTLS AND NOT CONFIG_NRF_SECURITY)
      zephyr_library_link_libraries(mbedTLS)
    endif()
  endif()
  # Mbed TLS's own heap holds a TLS connection's certificates and keys; under about 12 KB they can't be loaded, and every
  # connection fails with only a connect error. Zephyr's own default for the size is 512 bytes, and which default wins
  # depends on the order Kconfig reads them, as on Zephyr main (found 2026-11-23).
  if(CONFIG_TRACEGALE_TLS AND NOT CONFIG_TRACEGALE_MODEM_SOCKETS AND CONFIG_MBEDTLS_ENABLE_HEAP
     AND CONFIG_MBEDTLS_HEAP_SIZE LESS 12000)
    message(FATAL_ERROR
      "Tracegale: Mbed TLS's heap is ${CONFIG_MBEDTLS_HEAP_SIZE} bytes, too small to load TLS credentials, so every "
      "connection would fail. Set CONFIG_MBEDTLS_HEAP_SIZE=16384, or CONFIG_MBEDTLS_ENABLE_HEAP=n if your application "
      "already gives Mbed TLS the C library's heap.")
  endif()
  # Mbed TLS 3.6 (Zephyr v3.7 and v4.1 to v4.3) needs more for the handshake itself. On 2026-12-24, with a P-256 key and
  # Zephyr's default record sizes, a 12,000-byte heap loaded the credentials and then failed every handshake, and 14,000
  # worked; Mbed TLS 4 worked in 12,000. Smaller TLS records need less, so this only warns.
  if(CONFIG_TRACEGALE_TLS AND NOT CONFIG_TRACEGALE_MODEM_SOCKETS AND CONFIG_MBEDTLS_ENABLE_HEAP
     AND CONFIG_MBEDTLS_HEAP_SIZE LESS 14000 AND EXISTS "${ZEPHYR_MBEDTLS_MODULE_DIR}/include/mbedtls/build_info.h")
    file(STRINGS "${ZEPHYR_MBEDTLS_MODULE_DIR}/include/mbedtls/build_info.h" tg_mbedtls_major
         REGEX "^#define MBEDTLS_VERSION_MAJOR +3$")
    if(tg_mbedtls_major)
      message(WARNING
        "Tracegale: Mbed TLS's heap is ${CONFIG_MBEDTLS_HEAP_SIZE} bytes. Mbed TLS 3 needed about 14,000 for a TLS handshake "
        "in Tracegale's tests, and with less every connection may fail with a TLS error. Set CONFIG_MBEDTLS_HEAP_SIZE=16384 "
        "unless your application makes TLS records smaller.")
    endif()
  endif()
  # The key pair is made with Mbed TLS, or its PSA Crypto, whose headers come with its library target. Linked by name: the
  # Mbed TLS module defines the target after this one is read. The nRF Connect SDK's security library
  # puts its headers on the global include path itself.
  if(CONFIG_TRACEGALE_ENROLL AND CONFIG_MBEDTLS AND NOT CONFIG_NRF_SECURITY)
    zephyr_library_link_libraries(mbedTLS)
  endif()
  # A custom transport may need the identity too, for MQTT topics: see include/tracegale/transport.h. Enrollment checks it.
  if(CONFIG_TRACEGALE_TRANSPORT_MQTT OR CONFIG_TRACEGALE_TRANSPORT_CUSTOM OR CONFIG_TRACEGALE_ENROLL)
    zephyr_library_sources(src/identity.c)
  endif()
  zephyr_library_sources_ifdef(CONFIG_TRACEGALE_MQTT_CLIENT_OWN src/transport_mqtt.c)
  zephyr_library_sources_ifdef(CONFIG_TRACEGALE_MQTT_CLIENT_ZEPHYR src/transport_mqtt_zephyr.c)
  # mqtt_disconnect() took MQTT 5.0's parameters in Zephyr v4.2, and earlier in SDKs built on Zephyr, whose version numbers
  # can't tell, so its header says which.
  if(CONFIG_TRACEGALE_MQTT_CLIENT_ZEPHYR)
    file(STRINGS ${ZEPHYR_BASE}/include/zephyr/net/mqtt.h tg_mqtt_disconnect_param REGEX "struct mqtt_disconnect_param")
    if(tg_mqtt_disconnect_param)
      zephyr_library_compile_definitions(TG_MQTT_DISCONNECT_PARAM)
    endif()
  endif()
  # Zephyr's MQTT library opens its own TLS connection.
  if(CONFIG_TRACEGALE_TRANSPORT_HTTPS OR CONFIG_TRACEGALE_MQTT_CLIENT_OWN)
    zephyr_library_sources(src/connect.c src/tls_socket.c)
  endif()
  if(CONFIG_TRACEGALE_CRED_NRF_MODEM)
    zephyr_library_sources(src/cred_nrf_modem.c src/sha256.c)
  elseif(CONFIG_TRACEGALE_TLS)
    zephyr_library_sources(src/cred_tls.c)
  endif()
  zephyr_library_sources_ifdef(CONFIG_TRACEGALE_CRASH src/crash.c)
  zephyr_library_sources_ifdef(CONFIG_TRACEGALE_OTA src/ota.c)
  if(CONFIG_TRACEGALE_CRASH OR CONFIG_TRACEGALE_OTA)
    zephyr_library_sources(src/row.c)
  endif()
  if((CONFIG_TRACEGALE_CRASH OR CONFIG_TRACEGALE_OTA) AND NOT CONFIG_TRACEGALE_CRED_NRF_MODEM)
    zephyr_library_sources(src/sha256.c)
  endif()
  zephyr_library_sources_ifdef(CONFIG_TRACEGALE_CRASH_RAM src/crash_ram.c)
  if(CONFIG_TRACEGALE_METRICS)
    zephyr_library_sources(src/metrics.c)
    # The application's metrics are collected by the linker, so defining one needs no registration at run time.
    zephyr_linker_sources(DATA_SECTIONS metrics.ld)
    zephyr_iterable_section(NAME tracegale_metric GROUP DATA_REGION ${XIP_ALIGN_WITH_INPUT}
                            SUBALIGN ${CONFIG_LINKER_ITERABLE_SUBALIGN})
  endif()
  zephyr_library_sources_ifdef(CONFIG_TRACEGALE_LOGS src/logs.c src/logs_zephyr.c)
  zephyr_library_sources_ifdef(CONFIG_TRACEGALE_CRASH_REBOOT src/fatal.c)

  # Zephyr links with --build-id=none, and the last option wins.
  zephyr_library_sources(src/build_id.c)
  if(CONFIG_TRACEGALE_BUILD_ID)
    zephyr_ld_options(-Wl,--build-id=sha1)
    if(CONFIG_SOC_FAMILY_ESPRESSIF_ESP32)
      zephyr_linker_sources(RODATA build_id_rodata.ld)
    else()
      zephyr_linker_sources(SECTIONS build_id.ld)
    endif()
  else()
    zephyr_linker_sources(SECTIONS build_id_none.ld)
  endif()

  # Predictable random numbers would let an attacker recover TLS keys. See TRACEGALE_INSECURE_RANDOM_FOR_TESTS.
  if(CONFIG_TRACEGALE_TLS AND NOT CONFIG_TRACEGALE_MODEM_SOCKETS
     AND (CONFIG_TEST_RANDOM_GENERATOR OR NOT CONFIG_ENTROPY_HAS_DRIVER)
     AND NOT CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS)
    message(FATAL_ERROR
      "Tracegale: this build's TLS would use Zephyr's test random number generator, whose numbers are predictable, "
      "because the board has no random number driver here. If the chip has a random number generator, enable its "
      "device in the devicetree and its driver; otherwise use the vendor's SDK or provide a driver. "
      "Only for a simulator or emulator, set CONFIG_TRACEGALE_INSECURE_RANDOM_FOR_TESTS=y.")
  endif()

  # Zephyr's TCP keeps what it sent until it's acknowledged, up to 1,280 bytes, and copies it once more for each segment that carries
  # it. Without the buffers for both, it tries the same for ever, and the check-in ends without ever sending the message. 190 bytes are
  # for HTTP's header, with a server name of 40 characters, and for TLS around both. A segment has 40 of its own, or 60 with IPv6.
  if(CONFIG_TRACEGALE_TLS AND NOT CONFIG_TRACEGALE_MODEM_SOCKETS AND CONFIG_NET_NATIVE_TCP AND CONFIG_NET_BUF_FIXED_DATA_SIZE)
    math(EXPR tg_waiting "${CONFIG_TRACEGALE_MAX_MESSAGE} + 190")
    if(tg_waiting GREATER 1280)
      set(tg_waiting 1280)
    endif()
    if(CONFIG_NET_IPV6)
      set(tg_header 60)
    else()
      set(tg_header 40)
    endif()
    math(EXPR tg_buffers "2 * ((${tg_waiting} + ${tg_header} + ${CONFIG_NET_BUF_DATA_SIZE} - 1) / ${CONFIG_NET_BUF_DATA_SIZE})")
    if(CONFIG_NET_BUF_TX_COUNT LESS tg_buffers)
      message(FATAL_ERROR
        "Tracegale: CONFIG_NET_BUF_TX_COUNT=${CONFIG_NET_BUF_TX_COUNT} is too few. Zephyr's TCP could then never send a message of "
        "CONFIG_TRACEGALE_MAX_MESSAGE=${CONFIG_TRACEGALE_MAX_MESSAGE} bytes, so logs, crashes and updates would get stuck. "
        "Set at least CONFIG_NET_BUF_TX_COUNT=${tg_buffers}, or make CONFIG_TRACEGALE_MAX_MESSAGE smaller.")
    endif()
  endif()

  # The build file of an enrollment key sets CONFIG_TRACEGALE_ENROLL, which Kconfig drops without what it needs.
  if(NOT CONFIG_TRACEGALE_ENROLL AND NOT "${CONFIG_TRACEGALE_ENROLL_CERT}" STREQUAL "")
    message(WARNING
      "Tracegale: this build has an enrollment key's build file, but can't enroll. Enrollment needs settings storage "
      "(CONFIG_SETTINGS with a backend), to keep the device's key and certificate. Provision such devices with the web "
      "app's Add a device commands.")
  endif()
  if(CONFIG_TRACEGALE_ENROLL AND ("${CONFIG_TRACEGALE_SERVER_HOST}" STREQUAL "" OR "${CONFIG_TRACEGALE_SERVER_CA}" STREQUAL ""
     OR "${CONFIG_TRACEGALE_ENROLL_CERT}" STREQUAL ""))
    message(FATAL_ERROR
      "Tracegale: CONFIG_TRACEGALE_ENROLL needs the rest of an enrollment key's build file: the server's host, its CA and the "
      "claim certificate. Download tracegale.conf from the web app's Enrollment keys page, and build with "
      "-DEXTRA_CONF_FILE=tracegale.conf.")
  endif()

  if(NOT CONFIG_TRACEGALE_CORE)
    message(WARNING
      "Tracegale: this device has no way to reach the server, so it can't report anything.\n"
      "Tracegale uses the application's connection and doesn't turn on networking by itself. "
      "Give the application TCP networking (CONFIG_NETWORKING and CONFIG_NET_TCP), or provide your own connection.")
  endif()

  if(CONFIG_TRACEGALE_OTA_REQUIRED AND NOT CONFIG_TRACEGALE_OTA)
    message(FATAL_ERROR
      "Tracegale: CONFIG_TRACEGALE_OTA_REQUIRED is set, but OTA updates are off, so a device with this firmware could never "
      "be updated. Updates need a build with sysbuild and MCUboot in a mode with two slots, your own signing key, and "
      "CONFIG_SETTINGS with a backend, CONFIG_FLASH and CONFIG_FLASH_MAP. See \"Over-the-air updates\" in "
      "docs/firmware/README.md.")
  endif()

  if(NOT SYSBUILD)
    message(WARNING
      "Tracegale: OTA updates are off, because this build doesn't use sysbuild, so it has no bootloader.\n"
      "Run this once per workspace: west config build.sysbuild true")
  elseif(CONFIG_BOOTLOADER_MCUBOOT AND NOT CONFIG_TRACEGALE_OTA AND
         NOT (CONFIG_SETTINGS AND CONFIG_FLASH AND CONFIG_FLASH_MAP))
    # Not shown to an application that has all of this and turned updates off itself.
    message(WARNING
      "Tracegale: OTA updates are off, although this build has MCUboot.\n"
      "An update's progress is kept in the application's settings storage, so that it survives a power loss. "
      "Give the application CONFIG_SETTINGS with a backend, CONFIG_FLASH and CONFIG_FLASH_MAP.")
  elseif(CONFIG_TRACEGALE_OTA)
    message(NOTICE
      "Tracegale: OTA updates are on for this build. CONFIG_TRACEGALE_OTA=n turns them off, if the application updates "
      "itself another way.")
  endif()
endif()
