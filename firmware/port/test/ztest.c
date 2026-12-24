/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdarg.h>
#include <zephyr/ztest.h>

static struct ztest_suite *suites;
static struct ztest *tests;
static jmp_buf failed;

void ztest_add_suite(struct ztest_suite *suite)
{
	struct ztest_suite **at = &suites;

	while (*at != NULL && strcmp((*at)->name, suite->name) < 0) {
		at = &(*at)->next;
	}
	suite->next = *at;
	*at = suite;
}

void ztest_add(struct ztest *test)
{
	struct ztest **at = &tests;

	while (*at != NULL && strcmp((*at)->name, test->name) < 0) {
		at = &(*at)->next;
	}
	test->next = *at;
	*at = test;
}

void ztest_failed(const char *file, int line, const char *what, const char *format, ...)
{
	va_list args;

	printf("  %s:%d: expected that %s.", file, line, what);
	va_start(args, format);
	vprintf(format, args);
	va_end(args);
	printf("\n");
	longjmp(failed, 1);
}

void ztest_test_skip(void)
{
	longjmp(failed, 2);
}

/* port_sim.c */
void tg_sim_uptime(int64_t ms);

int main(int argc, char **argv)
{
	const char *uptime = getenv("TG_SIM_UPTIME_MS");

	if (uptime != NULL) {
		tg_sim_uptime(strtoll(uptime, NULL, 10));
	}
	/* Static, so that they survive the longjmp of a failed assertion. */
	static int passed, wrong;
	static struct ztest_suite *suite;
	static struct ztest *test;
	static void *fixture;
	static bool ok, skipped;

	for (suite = suites; suite != NULL; suite = suite->next) {
		fixture = NULL;
		if (setjmp(failed) == 0 && suite->setup != NULL) {
			fixture = suite->setup();
		}
		for (test = tests; test != NULL; test = test->next) {

			if (strcmp(test->suite, suite->name) != 0 || (argc > 1 && strstr(test->name, argv[1]) == NULL)) {
				continue;
			}
			ok = false;
			skipped = false;
			switch (setjmp(failed)) {
			case 0:
				if (suite->before != NULL) {
					suite->before(fixture);
				}
				test->run();
				ok = true;
				break;
			case 2:
				skipped = true;
				ok = true;
				break;
			default:
				break;
			}
			if (setjmp(failed) == 0) {
				if (suite->after != NULL) {
					suite->after(fixture);
				}
			} else {
				ok = false;
			}
			printf("%s %s.%s\n", ok ? (skipped ? "SKIP" : "PASS") : "FAIL", suite->name, test->name);
			passed += ok && !skipped;
			wrong += !ok;
		}
	}
	printf("%d passed, %d failed\n", passed, wrong);
	return wrong == 0 && passed > 0 ? 0 : 1;
}
