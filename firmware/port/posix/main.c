/*
 * SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
 * SPDX-License-Identifier: Apache-2.0
 *
 * A device that's a Linux program: it checks in with a server, reports metrics and logs, and says what happens. Its loop is the one
 * any other system has: call tracegale_run_engine(), and wait as long as it says.
 *
 * Usage: device <server> <port> <ca.der> <device.der> <device.key.der>    the first time
 *        device                                                           after that, from its storage, or if it enrolls
 *        device check                                                     to try the port, and the connection if it has a server
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <tracegale/port.h>
#include <tracegale/tracegale.h>
#include <tracegale/transport.h>

TRACEGALE_METRIC_COUNTER_DEFINE(rounds);

/* What to print for each kind of event, with its value if that says something. */
static const char *const events[] = {
	[TRACEGALE_EVENT_CHECKED_IN] = "checked in",
	[TRACEGALE_EVENT_FAILED] = "failed with error %d, and tries again",
	[TRACEGALE_EVENT_CRASH_SENT] = "sent a crash report",
	[TRACEGALE_EVENT_UPDATE_READY] = "downloaded an update",
	[TRACEGALE_EVENT_UPDATE_ENDED] = "update over, with result %d",
	[TRACEGALE_EVENT_ENROLLED] = "enrolled",
	[TRACEGALE_EVENT_WAITING_FOR_APPROVAL] = "waits for approval, and asks again in %d s",
};

static int provision(char **argv)
{
	static uint8_t der[2048];

	if (tracegale_provision_server(argv[1], (uint16_t)atoi(argv[2])) != 0) {
		return -1;
	}
	for (int i = 0; i < 3; i++) {
		FILE *file = fopen(argv[3 + i], "rb");
		size_t len = file != NULL ? fread(der, 1, sizeof(der), file) : 0;

		if (file != NULL) {
			fclose(file);
		}
		if (len == 0 || tracegale_provision_credential((enum tracegale_credential)i, der, len) != 0) {
			fprintf(stderr, "%s can't be used\n", argv[3 + i]);
			return -1;
		}
	}
	memset(der, 0, sizeof(der));
	return tracegale_provision_commit();
}

int main(int argc, char **argv)
{
	static const char started[] = "the program has started";
	struct tracegale_event event;

	if (argc == 2 && strcmp(argv[1], "check") == 0) {
		int wrong = tg_port_check();

		return wrong == 0 && (!tracegale_provisioned() || tracegale_check_link() == 0) ? 0 : 1;
	}
	(void)tracegale_get_event(&event);
	if (argc == 6 && provision(argv) != 0) {
		return 2;
	}
#if defined(CONFIG_TRACEGALE_ENROLL)
	const char *token = getenv("TRACEGALE_ENROLL_TOKEN");

	/* Only the first time: after that, the device has a certificate of its own. */
	if (token != NULL && !tracegale_provisioned() && tracegale_enroll(token) != 0) {
		fprintf(stderr, "this isn't an enrollment token\n");
		return 2;
	}
#endif
	tracegale_log(3, "example", started, sizeof(started) - 1);
	for (;;) {
		uint32_t wait = tracegale_run_engine();

		TRACEGALE_METRIC_ADD(rounds, 1);
		while (tracegale_get_event(&event)) {
			printf(events[event.kind], event.value);
			printf("\n");
			fflush(stdout);
		}
		tg_port_sleep_ms(wait < 1000 ? wait : 1000);
	}
}
