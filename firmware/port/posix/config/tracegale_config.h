/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * The example device's choices. Your own is a copy of firmware/port/tracegale_config.example.h with changes; this one includes that
 * file and changes a little, so that the example shows only what differs.
 */

#ifndef EXAMPLE_TRACEGALE_CONFIG_H_
#define EXAMPLE_TRACEGALE_CONFIG_H_

/* Made from an enrollment key's build file, if there's one: CMakeLists.txt. */
#include "tracegale_enroll.h"

#include "../../tracegale_config.example.h"

#undef CONFIG_TRACEGALE_HARDWARE
#define CONFIG_TRACEGALE_HARDWARE "linux"

#if defined(TRACEGALE_EXAMPLE_MQTT)
#undef CONFIG_TRACEGALE_TRANSPORT_HTTPS
#define CONFIG_TRACEGALE_TRANSPORT_MQTT 1
#undef CONFIG_TRACEGALE_SERVER_PORT
#define CONFIG_TRACEGALE_SERVER_PORT CONFIG_TRACEGALE_SERVER_PORT_MQTT
#define CONFIG_TRACEGALE_BINDING_MQTT 1
#endif

/* For "device check". */
#define CONFIG_TRACEGALE_LINK_CHECK 1

/* The program has one thread, but shows what a port with several needs. */
#undef TRACEGALE_PORT_THREADS
#define TRACEGALE_PORT_THREADS 1

/* Often, as it's for trying out. */
#undef CONFIG_TRACEGALE_CHECKIN_INTERVAL_S
#define CONFIG_TRACEGALE_CHECKIN_INTERVAL_S 10
#undef CONFIG_TRACEGALE_BACKOFF_MAX_S
#define CONFIG_TRACEGALE_BACKOFF_MAX_S 60

#endif /* EXAMPLE_TRACEGALE_CONFIG_H_ */
