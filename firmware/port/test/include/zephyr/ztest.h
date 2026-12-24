/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * The part of Ztest that Tracegale's tests use, so that the same test files run where there's no Zephyr. A failed assertion ends its
 * test, and the run goes on. Suites and tests run in the order of their names, as they do there.
 */

#ifndef TG_TEST_ZTEST_H_
#define TG_TEST_ZTEST_H_

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <tg_names.h>

typedef void *(*ztest_suite_setup_t)(void);
typedef void (*ztest_suite_t)(void *fixture);

struct ztest_suite {
	const char *name;
	void *predicate;
	ztest_suite_setup_t setup;
	ztest_suite_t before;
	ztest_suite_t after;
	ztest_suite_t teardown;
	struct ztest_suite *next;
};

struct ztest {
	const char *suite;
	const char *name;
	void (*run)(void);
	struct ztest *next;
};

void ztest_add_suite(struct ztest_suite *suite);
void ztest_add(struct ztest *test);
void ztest_failed(const char *file, int line, const char *what, const char *format, ...) __attribute__((noreturn, format(printf, 4, 5)));

#define ZTEST_SUITE(id, predicate_, setup_, before_, after_, teardown_)                                                         \
	static struct ztest_suite tg_suite_##id = {#id, predicate_, setup_, before_, after_, teardown_, NULL};                  \
	__attribute__((constructor)) static void tg_add_suite_##id(void)                                                        \
	{                                                                                                                       \
		ztest_add_suite(&tg_suite_##id);                                                                                \
	}                                                                                                                       \
	_Static_assert(1, "")
#define ZTEST(suite, id)                                                                                                        \
	static void tg_##suite##_##id(void);                                                                                    \
	static struct ztest tg_test_##suite##_##id = {#suite, #id, tg_##suite##_##id, NULL};                                    \
	__attribute__((constructor)) static void tg_add_##suite##_##id(void)                                                    \
	{                                                                                                                       \
		ztest_add(&tg_test_##suite##_##id);                                                                             \
	}                                                                                                                       \
	static void tg_##suite##_##id(void)

/** Ends the test, which counts neither as passed nor as failed. */
void ztest_test_skip(void) __attribute__((noreturn));

#define TC_PRINT(...) printf(__VA_ARGS__)

#define TG_ASSERT(cond, what, ...)                                                                                              \
	do {                                                                                                                    \
		if (!(cond)) {                                                                                                  \
			ztest_failed(__FILE__, __LINE__, what, " " __VA_ARGS__);                                                \
		}                                                                                                               \
	} while (0)
#define zassert_unreachable(...)           TG_ASSERT(false, "this isn't reached", __VA_ARGS__)
#define zassert_true(c, ...)               TG_ASSERT(c, #c, __VA_ARGS__)
#define zassert_false(c, ...)              TG_ASSERT(!(c), "not " #c, __VA_ARGS__)
#define zassert_ok(c, ...)                 TG_ASSERT((c) == 0, #c " is 0", __VA_ARGS__)
#define zassert_not_ok(c, ...)             TG_ASSERT((c) != 0, #c " isn't 0", __VA_ARGS__)
#define zassert_is_null(p, ...)            TG_ASSERT((p) == NULL, #p " is NULL", __VA_ARGS__)
#define zassert_not_null(p, ...)           TG_ASSERT((p) != NULL, #p " isn't NULL", __VA_ARGS__)
#define zassert_equal(a, b, ...)           TG_ASSERT((a) == (b), #a " equals " #b, __VA_ARGS__)
#define zassert_not_equal(a, b, ...)       TG_ASSERT((a) != (b), #a " differs from " #b, __VA_ARGS__)
#define zassert_equal_ptr(a, b, ...)       zassert_equal(a, b, __VA_ARGS__)
#define zassert_mem_equal(a, b, len, ...)  TG_ASSERT(memcmp(a, b, len) == 0, #a " holds " #b, __VA_ARGS__)
#define zassert_str_equal(a, b, ...)       TG_ASSERT(strcmp(a, b) == 0, #a " is " #b, __VA_ARGS__)
#define zassert_within(a, b, d, ...)       TG_ASSERT((a) >= (b) - (d) && (a) <= (b) + (d), #a " is near " #b, __VA_ARGS__)

#endif /* TG_TEST_ZTEST_H_ */
