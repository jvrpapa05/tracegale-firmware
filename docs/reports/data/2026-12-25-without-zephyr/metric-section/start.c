/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdint.h>
#include <stdlib.h>
extern uint32_t stack_top, data_load, data_start, data_end, bss_start, bss_end;
int main(void);
void reset(void)
{
	uint32_t *from = &data_load;
	for (uint32_t *to = &data_start; to < &data_end; to++) { *to = *from++; }
	for (uint32_t *to = &bss_start; to < &bss_end; to++) { *to = 0; }
	exit(main());
}
__attribute__((section(".vectors"), used)) static void *const vectors[] = {&stack_top, reset};
