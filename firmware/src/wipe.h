/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Clears key material that was on the stack. A compiler may leave out a memset of memory that nothing reads again, and a crash
 * report holds the crashing thread's whole stack, with whatever earlier calls left on it.
 */

#ifndef TG_WIPE_H_
#define TG_WIPE_H_

#include <stddef.h>
#include <stdint.h>

static inline void tg_wipe(void *secret, size_t len)
{
	volatile uint8_t *at = secret;

	while (len-- > 0) {
		*at++ = 0;
	}
}

#endif /* TG_WIPE_H_ */
