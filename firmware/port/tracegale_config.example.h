/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * The choices that Kconfig makes on Zephyr, for a project without it. Copy this file into a folder of your own as
 * tracegale_config.h, and change what you need. The values here are Kconfig's defaults, and docs/firmware/README.md says what
 * each is for. An option that's off isn't defined, rather than defined as 0.
 */

#ifndef TRACEGALE_CONFIG_H_
#define TRACEGALE_CONFIG_H_

/* --- What the server shows about the device --- */

#define APP_VERSION_STRING "1.0.0"
#define CONFIG_TRACEGALE_HARDWARE "my-board"

/* --- How it reaches the server: one of these three --- */

/* HTTPS or MQTT, on a TLS connection that the port opens: tg_port_tls_open() and the others with it. */
#define CONFIG_TRACEGALE_TRANSPORT_HTTPS 1
/* #define CONFIG_TRACEGALE_TRANSPORT_MQTT 1 */
/* Or a connection of your own, such as a modem's: a tg_link from tracegale/transport.h. */
/* #define CONFIG_TRACEGALE_TRANSPORT_CUSTOM 1 */

/* --- What it does --- */

/* Keeps the server's name, the credentials and an update's progress, with tg_port_storage_write() and the others. */
#define CONFIG_SETTINGS 1

#define CONFIG_TRACEGALE_METRICS 1

/* What the application gives to tracegale_log(), up to this level: 1 error, 2 warning, 3 information, 4 debug. */
#define CONFIG_TRACEGALE_LOGS 1
#define CONFIG_TRACEGALE_LOGS_LEVEL 3
#define CONFIG_TRACEGALE_LOGS_BUFFER_SIZE 2048
/* Keeps the last lines through a reset, if the linker script has a section .noinit in RAM that the start-up code leaves alone. */
/* #define CONFIG_TRACEGALE_LOGS_KEEP 1 */

/* Updates over the air: the functions with tg_port_slot_ and what follows them, and a bootloader that checks signatures. */
/* #define CONFIG_TRACEGALE_OTA 1 */

/* Crash reports: the functions with tg_port_crash_. */
/* #define CONFIG_TRACEGALE_CRASH 1 */

/* The linker script has a section .noinit, in RAM that the start-up code leaves alone. Then a device that crashes again and again gets the
 * update that mends it sooner, and tracegale_crashes_in_a_row() counts. A fault handler of yours calls tracegale_crashed().
 */
/* #define TRACEGALE_PORT_NOINIT 1 */

/* Enrollment: the device makes its own key on its first start, and gets its certificate from the server. It needs PSA Crypto,
 * from Mbed TLS 3.6 or 4, and the values in an enrollment key's build file, tracegale.conf. README.md turns that file into
 * tracegale_enroll.h.
 */
/* #include "tracegale_enroll.h" */

/* Only while you write your port: tracegale_check_link(), which tries the connection step by step. */
/* #define CONFIG_TRACEGALE_LINK_CHECK 1 */

/* 1 if more than one thread calls Tracegale: then the port also has tg_port_mutex_lock() and the others with it. */
#define TRACEGALE_PORT_THREADS 0

/* --- When --- */

#define CONFIG_TRACEGALE_CHECKIN_INTERVAL_S 3600
/* The first and longest wait before trying again after a failure. */
#define CONFIG_TRACEGALE_BACKOFF_MIN_S 5
#define CONFIG_TRACEGALE_BACKOFF_MAX_S 3600
#define CONFIG_TRACEGALE_TIMEOUT_MS 30000
/* Not defined if the application says when its connection is up, with tracegale_link_set(). */
#define CONFIG_TRACEGALE_LINK_UP_AT_BOOT 1

/* --- Fine tuning --- */

/* What tg_port_log() gets, by level. */
#define CONFIG_TRACEGALE_LOG_LEVEL 3
#if !defined(CONFIG_TRACEGALE_SERVER_PORT_HTTPS)
#define CONFIG_TRACEGALE_SERVER_PORT_HTTPS 8443
#endif
#if !defined(CONFIG_TRACEGALE_SERVER_PORT_MQTT)
#define CONFIG_TRACEGALE_SERVER_PORT_MQTT 8883
#endif
#define CONFIG_TRACEGALE_HOST_MAX_LEN 64
#define CONFIG_TRACEGALE_CRED_MAX_SIZE 512
#define CONFIG_TRACEGALE_LOGS_LINE_MAX 128
#define CONFIG_TRACEGALE_LOGS_MESSAGES_PER_CHECK_IN 8
#define CONFIG_TRACEGALE_OTA_CONFIRM 1
#define CONFIG_TRACEGALE_OTA_CONFIRM_TIMEOUT_S 900
#define CONFIG_TRACEGALE_OTA_MAX_ATTEMPTS 3
#define CONFIG_TRACEGALE_OTA_HOLD_S 3600
#define CONFIG_TRACEGALE_OTA_ERASE_STEP 32768
#define CONFIG_TRACEGALE_OTA_WINDOW 4
#define CONFIG_TRACEGALE_OTA_BYTES_PER_CHECK_IN 0
#if defined(CONFIG_TRACEGALE_OTA)
#define CONFIG_TRACEGALE_MAX_MESSAGE 1024
#elif defined(CONFIG_TRACEGALE_ENROLL)
#define CONFIG_TRACEGALE_MAX_MESSAGE 640
#elif defined(CONFIG_TRACEGALE_CRASH)
#define CONFIG_TRACEGALE_MAX_MESSAGE 512
#else
#define CONFIG_TRACEGALE_MAX_MESSAGE 256
#endif

/* --- What follows from the above --- */

#define CONFIG_TRACEGALE 1
#define CONFIG_TRACEGALE_CORE 1
#define CONFIG_TRACEGALE_RESET_REASON 1
#if defined(CONFIG_TRACEGALE_ENROLL)
/* tg_port_device_id() gives the serial number it enrolls with. */
#define CONFIG_HWINFO 1
#define CONFIG_MBEDTLS_PSA_CRYPTO_C 1
#if !defined(CONFIG_TRACEGALE_ENROLL_TOKEN)
#define CONFIG_TRACEGALE_ENROLL_TOKEN ""
#endif
#endif
#if defined(CONFIG_TRACEGALE_TRANSPORT_MQTT)
#define CONFIG_TRACEGALE_BINDING_MQTT 1
#endif
#if !defined(CONFIG_TRACEGALE_SERVER_PORT) && defined(CONFIG_TRACEGALE_BINDING_MQTT)
#define CONFIG_TRACEGALE_SERVER_PORT CONFIG_TRACEGALE_SERVER_PORT_MQTT
#elif !defined(CONFIG_TRACEGALE_SERVER_PORT)
#define CONFIG_TRACEGALE_SERVER_PORT CONFIG_TRACEGALE_SERVER_PORT_HTTPS
#endif

#endif /* TRACEGALE_CONFIG_H_ */
