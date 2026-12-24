/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Over-the-air updates: an image is downloaded into MCUboot's second slot, and MCUboot decides whether it runs.
 */

#ifndef TG_OTA_H_
#define TG_OTA_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <tracegale/tracegale.h>

/** At boot, after settings are ready: works out what became of an update that was in progress. */
void tg_ota_boot(void);

/**
 * The trial of a new image starts counting: at boot on a link that's up, or else when the application says its link is
 * up or an attempt begins, whichever comes first. Called again, it does nothing.
 */
void tg_ota_trial_start(void);

/** After the server accepted HELLO: a new image that can reach the server is confirmed, so MCUboot keeps it. */
void tg_ota_connected(void);

/** After the connection closed: restarts if a downloaded image is waiting to be installed. */
void tg_ota_closed(void);

/** How the last update ended, while the server hasn't been told yet, or TRACEGALE_UPDATE_NO_RESULT. */
enum tracegale_update_result tg_ota_ended(void);

/** Fills in the update fields. */
void tg_ota_status(struct tracegale_status *out);

#endif /* TG_OTA_H_ */
