/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * samples/connect with its own loop, which times every call of the engine. "steps" in the shell shows the figures, and starts again.
 */

#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>
#include <tracegale/tracegale.h>

static K_SEM_DEFINE(wake, 0, 1);
static uint32_t longest, calls, sum_us, over_1ms;
static uint32_t top[8];

static void on_wake(void *context)
{
	k_sem_give(context);
}

static int cmd_steps(const struct shell *sh, size_t argc, char **argv)
{
	shell_print(sh, "steps: longest %u us, %u calls, %u us in all, %u over 1 ms, top %u %u %u %u %u %u", longest, calls, sum_us, over_1ms,
		    top[0], top[1], top[2], top[3], top[4], top[5]);
	longest = calls = sum_us = over_1ms = 0;
	memset(top, 0, sizeof(top));
	return 0;
}
SHELL_CMD_REGISTER(steps, NULL, "How long the engine's calls took, and start again", cmd_steps);

int main(void)
{
	tracegale_set_wake_handler(on_wake, &wake);
	for (;;) {
		uint32_t before = k_cycle_get_32();
		uint32_t wait = tracegale_run_engine();
		uint32_t us = k_cyc_to_us_ceil32(k_cycle_get_32() - before);

		calls++;
		sum_us += us;
		longest = MAX(longest, us);
		over_1ms += us > 1000;
		for (int i = 0; i < ARRAY_SIZE(top); i++) {
			if (us > top[i]) {
				uint32_t was = top[i];

				top[i] = us;
				us = was;
			}
		}
		(void)k_sem_take(&wake, wait == TRACEGALE_ENGINE_IDLE ? K_FOREVER : K_MSEC(wait));
	}
}
