/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * Shows state and provisions a device. Credentials can be written here but are never printed.
 */

#include <stdlib.h>
#include <string.h>
#include <zephyr/shell/shell.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/base64.h>
#include <zephyr/sys/util.h>

#include <tracegale/tracegale.h>
#include <tracegale/version.h>

#include "build_id.h"
#include "core.h"
#if defined(CONFIG_TRACEGALE_METRICS)
#include <zephyr/sys/iterable_sections.h>
#include "metrics.h"
#endif
#if defined(CONFIG_TRACEGALE_LOGS)
#include "logs.h"
#endif
#include "store.h"
#if defined(CONFIG_TRACEGALE_ENROLL)
#include "enroll.h"
#endif
#include "wipe.h"

static const char *const state_names[] = {"unprovisioned", "connecting", "idle", "backing off", "waiting for link"};


/* The reset reasons of docs/protocol/README.md. */
static const char *const reset_names[] = {"unknown", "power on", "reset pin", "software", "watchdog", "brownout", "debugger",
					  "CPU lockup", "wake from low power"};

static const char *name_of(const char *const names[], size_t count, unsigned int value)
{
	return value < count ? names[value] : "?";
}

/* The shell's own attempts are refused while the application says its link is down: on a link it powers, such as a modem,
 * they could only fail, and the failure would stay in last_error. Unused in a build with neither of the shell's attempts: no
 * Tracegale thread, and a shell stack too small for TLS.
 */
static __maybe_unused bool link_refused(const struct shell *sh)
{
	if (tg_core_link_up()) {
		return false;
	}
	shell_error(sh, "the application says its link is down, with tracegale_link_set(false); it checks in when the "
			"application brings the link up");
	return true;
}

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	struct tracegale_status s;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	tracegale_get_status(&s);
	shell_print(sh, "firmware: %s", tg_core_fw_version());
	shell_print(sh, "tracegale: %s", tracegale_version());
	shell_print(sh, "state: %s", state_names[s.state]);
	shell_print(sh, "server: %s:%u", tg_store_ready() ? tg_store_host() : "none", tg_store_port());
	shell_print(sh, "binding: %s", IS_ENABLED(CONFIG_TRACEGALE_BINDING_MQTT) ? "mqtt" : "https");
#if defined(CONFIG_TRACEGALE_ENROLL)
	shell_print(sh, "serial: %s%s", tg_enroll_serial(),
		    tg_store_ready() ? "" : (tg_enroll_wanted() ? ", enrolling" : ", needs a token: tracegale enroll <token>"));
#endif
	shell_print(sh, "attempts: %u", s.attempts);
	shell_print(sh, "successes: %u", s.successes);
	shell_print(sh, "last error: %d (%s), detail %d", s.last_error, tg_error_name(s.last_error), s.last_error_detail);
	shell_print(sh, "last server error: %u", s.last_server_error);
	shell_print(sh, "last message: %u", s.last_message_id);
	shell_print(sh, "next attempt: %u s", s.next_attempt_s);
	shell_print(sh, "stack free: %u", s.stack_free);
	if (!IS_ENABLED(CONFIG_TRACEGALE_AUTOSTART)) {
		shell_print(sh, "longest step: %u ms", s.longest_step_ms);
	}
	shell_print(sh, "reset reason: %u (%s)", s.reset_reason, name_of(reset_names, ARRAY_SIZE(reset_names), s.reset_reason));

	const uint8_t *id;
	size_t len = tg_build_id(&id);
	char hex[2 * TG_BUILD_ID_MAX + 1] = "none";

	if (len > 0) {
		(void)bin2hex(id, len, hex, sizeof(hex));
	}
	if (s.muted_below > 0) {
		shell_print(sh, "muted below priority: %d", s.muted_below);
	}
#if defined(CONFIG_TRACEGALE_CRASH)
	shell_print(sh, "crash waiting: %u bytes", s.crash_pending);
	shell_print(sh, "crashes sent: %u", s.crashes_sent);
#endif
#if defined(CONFIG_TRACEGALE_OTA)
	static const char *const update_names[] = {"none", "downloading", "restart pending", "testing", "reporting"};

	shell_print(sh, "update: %s, %u of %u bytes", update_names[s.update_state], s.update_offset, s.update_total);
	shell_print(sh, "last update result: %u", s.update_result);
#endif
#if defined(CONFIG_TRACEGALE_METRICS)
	shell_print(sh, "metric reports sent: %u", s.metrics_sent);
#endif
#if defined(CONFIG_TRACEGALE_LOGS)
	shell_print(sh, "log records sent: %u, waiting: %u, dropped: %u", s.logs_sent, s.logs_waiting, s.logs_dropped);
#endif
	/* Always the last line, which tests rely on. */
	shell_print(sh, "build id: %s", hex);
	return 0;
}

#if defined(CONFIG_TRACEGALE_LOGS)
static int cmd_logs(const struct shell *sh, size_t argc, char **argv)
{
	static const char level_names[] = "?EWID";
	struct tg_logs_state state;
	struct tg_logs_record record;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	tg_logs_state_get(&state);
	shell_print(sh, "%u records waiting, %zu of %u bytes, %u dropped", state.waiting, state.used,
		    CONFIG_TRACEGALE_LOGS_BUFFER_SIZE, state.dropped);
	for (uint32_t i = 0; tg_logs_peek(i, &record); i++) {
		shell_print(sh, "%u %llu ms %c %s: %s", record.seq, (unsigned long long)record.uptime_ms,
			    level_names[MIN(record.level, 4)], record.module, record.text);
	}
	return 0;
}
#endif

#if defined(CONFIG_TRACEGALE_METRICS)
/* What the next report would hold. Looking doesn't change it. */
static int cmd_metrics(const struct shell *sh, size_t argc, char **argv)
{
	static const char *const names[TG_SYS_COUNT + 1] = {
		[TG_SYS_UPTIME_S] = "uptime_s",
		[TG_SYS_HEAP_FREE] = "heap_free",
		[TG_SYS_HEAP_LOW] = "heap_low",
		[TG_SYS_STACK_LOW] = "stack_low",
		[TG_SYS_CPU_LOAD] = "cpu_load",
		[TG_SYS_NET_SENT] = "net_sent",
		[TG_SYS_NET_RECEIVED] = "net_received",
		[TG_SYS_CHECKIN_FAILURES] = "checkin_failures",
		[TG_SYS_CHECKIN_MS] = "checkin_ms",
	};
	struct tg_metrics_system system;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	tg_metrics_system_get(&system);
	for (size_t i = 0; i < system.count; i++) {
		shell_print(sh, "system %s: %u", names[system.key[i]], system.value[i]);
	}
	STRUCT_SECTION_FOREACH(tracegale_metric, metric) {
		shell_print(sh, "%s %s: %d", metric->kind == TRACEGALE_METRIC_COUNTER ? "counter" : "gauge", metric->name,
			    metric->value);
	}
	return 0;
}
#endif

#if defined(CONFIG_TRACEGALE_SHELL_PROVISION)
static int cmd_server(const struct shell *sh, size_t argc, char **argv)
{
	/* Without a port, the one for this firmware's binding. */
	long port = argc > 2 ? strtol(argv[2], NULL, 10) : 0;
	int rc;

	rc = (port >= 0 && port <= UINT16_MAX && (argc == 2 || port > 0)) ? tracegale_provision_server(argv[1], port)
									    : -TRACEGALE_ERR_BAD_ARGUMENT;
	if (rc != 0) {
		shell_error(sh, "error %d", -rc);
	}
	return rc;
}

static int cmd_cred(const struct shell *sh, size_t argc, char **argv)
{
	static const char *const names[TRACEGALE_CREDENTIAL_COUNT] = {"ca", "cert", "key"};
	uint8_t decoded[192];
	size_t len = 0;
	int type = -1;

	ARG_UNUSED(argc);
	for (int i = 0; i < TRACEGALE_CREDENTIAL_COUNT; i++) {
		if (strcmp(argv[1], names[i]) == 0) {
			type = i;
		}
	}
	if (type < 0) {
		shell_error(sh, "unknown credential %s: use ca, cert or key", argv[1]);
		return -EINVAL;
	}
	if (strcmp(argv[2], "clear") == 0) {
		tg_store_clear_pending(type);
		/* A total like every other cred line, so a paste shows each credential starting again. */
		shell_print(sh, "%s: 0 bytes", names[type]);
		return 0;
	}
	if (base64_decode(decoded, sizeof(decoded), &len, argv[2], strlen(argv[2])) != 0) {
		tg_wipe(decoded, sizeof(decoded));
		shell_error(sh, "not valid base64, or a piece over %u bytes", (unsigned int)sizeof(decoded));
		return -EINVAL;
	}
	int rc = tg_store_append(type, decoded, len);

	/* The buffer held key material. */
	tg_wipe(decoded, sizeof(decoded));
	if (rc != 0) {
		shell_error(sh, "error %d: credential too large", -rc);
		return rc;
	}
	shell_print(sh, "%s: %u bytes", names[type], (unsigned int)tg_store_pending_len(type));
	return 0;
}
#endif

/*
 * The commands that follow carry a private key, or an enrollment token, and the terminal would keep them in its scroll-back.
 * The shell shows nothing of what's typed until commit or erase. Not stars, with shell_obscure_set(): when a log line comes in the
 * middle of a line, the shell prints what was typed so far again, and then in full, unless it shows nothing at all. The lines still
 * reach the shell's history, in RAM until the device restarts.
 */

/* Whether it's Tracegale that hides, so that commit never shows what an application hid itself, and whether the shell showed what's
 * typed before that.
 */
static bool hidden;
static bool shown_before;

static int cmd_hide(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (!hidden) {
		hidden = true;
		shown_before = shell_echo_set(sh, false) == 1;
	}
	shell_print(sh, "what you type is hidden until tracegale commit, erase or enroll");
	return 0;
}

static __maybe_unused void unhide(const struct shell *sh)
{
	if (hidden) {
		hidden = false;
		shell_echo_set(sh, shown_before);
	}
}

#if defined(CONFIG_TRACEGALE_SHELL_PROVISION)
static int cmd_commit(const struct shell *sh, size_t argc, char **argv)
{
	int rc = tracegale_provision_commit();

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	unhide(sh);
	if (rc == -TRACEGALE_ERR_BAD_ARGUMENT) {
		shell_error(sh, "error %d: a credential is incomplete, doubled, or the key doesn't match the certificate. "
				"Check each cred total; the log says which", -rc);
		return rc;
	}
	if (rc != 0) {
		shell_error(sh, "error %d", -rc);
		return rc;
	}
	shell_print(sh, "provisioned");
	return 0;
}

static int cmd_erase(const struct shell *sh, size_t argc, char **argv)
{
	int rc = tracegale_provision_erase();

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	unhide(sh);
	if (rc != 0) {
		shell_error(sh, "error %d", -rc);
		return rc;
	}
	shell_print(sh, "erased");
	return 0;
}

#endif

#if defined(CONFIG_TRACEGALE_ENROLL)
static int cmd_enroll(const struct shell *sh, size_t argc, char **argv)
{
	int rc = argc > 2 ? tracegale_set_serial(argv[2]) : 0;

	unhide(sh);
	if (rc != 0) {
		shell_error(sh, "error %d: a serial is 1 to 64 printable characters, without spaces", -rc);
		return rc;
	}
	rc = tracegale_enroll(argv[1]);
	if (rc != 0) {
		shell_error(sh, "error %d: %s", -rc,
			    rc == -TRACEGALE_ERR_BAD_ARGUMENT ? "not an enrollment token, which starts tge_ and has 47 characters" : "can't keep it");
		return rc;
	}
	shell_print(sh, "enrolling");
	return 0;
}
#endif

/* Without Tracegale's thread, the shell's checkin runs the attempt on the shell's own thread, so only where that thread has
 * a stack large enough for TLS.
 */
#if defined(CONFIG_TRACEGALE_AUTOSTART) || CONFIG_SHELL_STACK_SIZE >= 4096
#define HAS_CHECKIN 1
#endif

static int cmd_mute(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	char level = argv[1][0];

	if (argv[1][1] != '\0' || level < '0' || level > '3') {
		shell_error(sh, "use 0 (none), 2 (metrics and logs) or 3 (all reports)");
		return -EINVAL;
	}
	tracegale_mute(level - '0');
	return 0;
}

static int cmd_connect(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (!tg_core_engine_runs()) {
		shell_error(sh, "this build has no Tracegale thread (CONFIG_TRACEGALE_AUTOSTART=n), and the application doesn't "
				"call tracegale_run_engine(), so this does nothing: it checks in with tracegale_check_in()%s",
			    IS_ENABLED(HAS_CHECKIN) ? ", and tracegale checkin makes one attempt on the shell's thread" : "");
		return -ENOTSUP;
	}
	if (link_refused(sh)) {
		return -ENETDOWN;
	}
	tracegale_connect_now();
	return 0;
}

#if defined(HAS_CHECKIN)
static int cmd_check_in(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (link_refused(sh)) {
		return -ENETDOWN;
	}
	int rc = tracegale_check_in(K_SECONDS(120));

	if (rc != 0) {
		shell_error(sh, "error %d", -rc);
		return rc;
	}
	shell_print(sh, "checked in");
	return 0;
}
#endif

#if defined(CONFIG_TRACEGALE_SHELL_TEST)
static void (*volatile test_null)(void);

/* Kept out of line, so that a backtrace shows these frames. */
static __attribute__((noinline)) void test_crash_deepest(int how)
{
	if (how == 0) {
		k_oops();
	}
	if (how == 2) {
		test_null();
	}
	/* An undefined instruction: a real CPU fault, rather than the kernel's own oops. */
	__builtin_trap();
}

static __attribute__((noinline)) void test_crash_middle(int how)
{
	test_crash_deepest(how);
	/* Stops a tail call, which would leave this frame out. */
	__asm__ volatile("" ::: "memory");
}

static int cmd_test_crash(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	shell_print(sh, "crashing with k_oops()");
	test_crash_middle(0);
	return 0;
}

static int cmd_test_fault(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	shell_print(sh, "crashing with an undefined instruction");
	test_crash_middle(1);
	return 0;
}

static int cmd_test_null(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	shell_print(sh, "crashing with a call through a null pointer");
	test_crash_middle(2);
	return 0;
}

#if defined(CONFIG_TRACEGALE_LINK_CHECK) && defined(HAS_CHECKIN)
/* Where the findings go as they come. The log's lines would wait until the command is over, and some could be lost meanwhile. */
static const struct shell *link_shell;

static void say_link(bool wrong, const char *text)
{
	if (wrong) {
		shell_error(link_shell, "%s", text);
	} else {
		shell_print(link_shell, "%s", text);
	}
}

static int cmd_test_link(const struct shell *sh, size_t argc, char **argv)
{
	int rc;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	shell_print(sh, "trying the connection, which can take a minute or two");
	link_shell = sh;
	rc = tg_core_check_link(say_link);
	if (rc < 0) {
		shell_error(sh, "not tried: error %d (%s)", -rc, tg_error_name(rc));
	} else {
		shell_print(sh, "connection: %d wrong", rc);
	}
	return rc == 0 ? 0 : -EIO;
}
#endif

SHELL_STATIC_SUBCMD_SET_CREATE(tracegale_test_cmds,
	SHELL_CMD_ARG(crash, NULL, "Crash with k_oops(), to test crash reports", cmd_test_crash, 1, 0),
	SHELL_CMD_ARG(fault, NULL, "Crash with a CPU fault, to test crash reports", cmd_test_fault, 1, 0),
	SHELL_CMD_ARG(null, NULL, "Crash by calling a null pointer, to test crash reports", cmd_test_null, 1, 0),
#if defined(CONFIG_TRACEGALE_LINK_CHECK) && defined(HAS_CHECKIN)
	SHELL_CMD_ARG(link, NULL, "Try the connection to the server step by step", cmd_test_link, 1, 0),
#endif
	SHELL_SUBCMD_SET_END);
#define TEST_CMDS (&tracegale_test_cmds)
#else
/* Zephyr's conditional command still names its subcommands when it's off. */
#define TEST_CMDS NULL
#endif

SHELL_STATIC_SUBCMD_SET_CREATE(tracegale_cmds,
	SHELL_CMD_ARG(status, NULL, "Show state", cmd_status, 1, 0),
#if defined(CONFIG_TRACEGALE_SHELL_PROVISION)
	SHELL_CMD_ARG(server, NULL, "Set the server: <host> [port], the port for this firmware's binding if left out",
		      cmd_server, 2, 1),
	SHELL_CMD_ARG(cred, NULL, "Add a piece of a credential, and check the total it reports: <ca|cert|key> <base64|clear>",
		      cmd_cred, 3, 0),
#endif
	SHELL_CMD_ARG(hide, NULL, "Hide what you type, such as a key or token, until commit, erase or enroll", cmd_hide, 1, 0),
#if defined(CONFIG_TRACEGALE_SHELL_PROVISION)
	SHELL_CMD_ARG(commit, NULL, "Use and store what was provisioned", cmd_commit, 1, 0),
	SHELL_CMD_ARG(erase, NULL, "Forget the server and credentials", cmd_erase, 1, 0),
#endif
#if defined(CONFIG_TRACEGALE_ENROLL)
	SHELL_CMD_ARG(enroll, NULL, "Enroll with the token of this build's enrollment key: <token> [serial, if not the chip's ID]",
		      cmd_enroll, 2, 1),
#endif
	SHELL_CMD_ARG(connect, NULL, "Attempt now", cmd_connect, 1, 0),
	SHELL_CMD_ARG(mute, NULL, "Hold back reports: 2 metrics and logs, 3 all, 0 none", cmd_mute, 2, 0),
#if defined(HAS_CHECKIN)
	SHELL_CMD_ARG(checkin, NULL, "Attempt now, wait for it, and say how it went", cmd_check_in, 1, 0),
#endif
#if defined(CONFIG_TRACEGALE_LOGS)
	SHELL_CMD_ARG(logs, NULL, "Show the log records waiting to be sent", cmd_logs, 1, 0),
#endif
#if defined(CONFIG_TRACEGALE_METRICS)
	SHELL_CMD_ARG(metrics, NULL, "Show what the next metric report would hold", cmd_metrics, 1, 0),
#endif
	SHELL_COND_CMD(CONFIG_TRACEGALE_SHELL_TEST, test, TEST_CMDS, "Crash on purpose, or try the connection", NULL),
	SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(tracegale, &tracegale_cmds, "Tracegale fleet firmware stack", NULL);
