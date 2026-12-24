/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
struct metric { const char *name; int value; unsigned char kind; };
struct metric battery __attribute__((used, section("tracegale_metric"))) = {"battery_mv", 0, 7};
struct metric usual = {"usual", 0, 7};
extern struct metric __start_tracegale_metric[], __stop_tracegale_metric[];
int main(void)
{
	volatile struct metric *m = __start_tracegale_metric;
	printf("in its own section, at %p: kind %d, name %s\n", (void *)m, m->kind, m->name == NULL ? "(null)" : "set");
	printf("%d in the list\n", (int)(__stop_tracegale_metric - __start_tracegale_metric));
	printf("in .data, at %p: kind %d, name %s\n", (void *)&usual, usual.kind, usual.name);
	return 0;
}
