/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */

#include <tracegale/version.h>

const char *tracegale_version(void)
{
	return TRACEGALE_VERSION_STRING;
}

#if !defined(CONFIG_TRACEGALE_RESET_REASON)
#include <errno.h>
#include <tracegale/tracegale.h>

/* Without reset reasons, an application calling these still links. */
int tracegale_reset_cause(uint32_t *bits)
{
	(void)bits;
	return -ENOTSUP;
}

void tracegale_set_reset_cause(uint32_t bits)
{
	(void)bits;
}
#endif
