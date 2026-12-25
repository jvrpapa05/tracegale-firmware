# Security review before version 1

**Headline:** eighteen weaknesses found in 1.0.0-rc.29, all fixed in 1.0.0-rc.30. None let a stranger in. Four were of medium severity: each
needed an account, a device or a server that was already taken over, or a login gate in front of the server.

## How

The whole code was read against written lists, not looked over: the server against OWASP's ASVS 5.0, its containers against the CIS
Docker Benchmark, and TLS against RFC 9325. The firmware was read as if its server were hostile, and the server as if every device were.
What reading suggested was then tried, on a running server and on emulated devices. Every fix has a test that fails without it.

## What was found

| Severity | Where | What could happen | Now |
|---|---|---|---|
| Medium | Symbol files | Two projects that upload the same build share one file, so one project could replace the other's. Its crashes would then be decoded wrongly | Files are kept by their content, and each project has its own |
| Medium | Limits | One taken-over device could fill the database: crashes and check-ins had only a rate, about 7 GB a day | 50 crashes a day for each device, and a limit of its own for check-ins |
| Medium | CI script | Python follows a redirect with the token. A login gate in front of the server redirects to its own address, which then got the deploy token | It follows none, and says what's wrong |
| Medium | Firmware, both links | A breached server that never stops sending kept one call of the engine busy, and so the application that runs it | A call reads one reply at most, then gives the turn back. The reply's deadline does the rest |
| Low | Passwords | Only 17 common passwords were refused | The 10,000 most common of 12 characters or more, repetitions, and the product's name |
| Low | Passwords | Wrong tries at **Change password** weren't counted, so an open session could be used to guess the password | They count as at the login |
| Low | Sessions | Another site on the same domain could set the session cookie | Cookie names that browsers protect (`__Host-`) |
| Low | Sessions | The same for the cookie used during single sign-on | `__Secure-` |
| Low | Login | A form on another site could log a browser in to someone else's account | Requests that come from other sites are refused |
| Low | Single sign-on | With **Keep me signed in**, someone removed at the provider stayed for up to 30 days | Always 12 hours at most |
| Low | Deploy tokens | One could read any rollout of its project, with its devices | Only rollouts to its own cohorts |
| Low | Enrollment | One leaked key could add 1.7 million devices a day | 10,000 a day for each key |
| Low | MQTT | The broker took older ciphers with TLS 1.2 | The same three as for HTTPS |
| Low | Containers | The database's had rights it didn't need, and most had no limit on processes | A read-only disk, no rights, and limits |
| Low | AI agent tool | It followed redirects, took `..` as an ID, and sent any file as an image before the server refused it | None of these |
| Low | Firmware | Copies of keys on the stack were cleared in a way that a compiler may leave out, and a crash report holds the stack | Cleared for certain |
| Low | Firmware | A breached server could keep a crash's upload going without end | A limit, also in the [specification](../protocol/specification.md) |
| Low | Updater | It left Docker volumes behind | Removed |

Three documents were wrong too: who may download coredumps, which certificates the server's CA signs, and the threat model, which is
[rewritten](../security/threat-model.md).

## What held

- **Roles.** Every route has one, and a test tries each as every role.
- **Passwords, sessions, tokens and the first account's code:** hashed, random and limited as they should be.
- **The database.** No query is put together from what someone sends.
- **Certificates.** Who a device is can't be forged, over HTTPS or MQTT, and a revoked one is out at its next message.
- **The decoder and the updater.** Neither has a network, and each does one thing.
- **Uploaded images.** Damaged, unsigned, padded and publicly signed ones are all refused.
- **The firmware's parsers,** under 35 million fuzzed inputs in this review. No memory error.
- **Updates.** Every size and offset from the server is checked before anything is written.

## Accepted

- A registry can't forge a release, but could hide that there's a newer one.
- An account's API tokens have no end date.
- Someone with a device and a debugger can read its key, unless the chip's readout protection is on. The guide now says so.

## Limits

The project reviewed its own code. Nobody from outside has, and there was no attack on real hardware, such as on its power or its debug
port. Zephyr, Mbed TLS, MCUboot, nginx, PostgreSQL and GDB were taken as they are.

## How to repeat it

```sh
# The firmware's parsers, with the rule that one call reads one reply at most.
scripts/ci/fuzz-firmware.sh 40
# The server: its rules, roles, limits and parsers, and known vulnerabilities in everything it runs.
scripts/ci/server-check.sh
```

What TLS each port agrees to, and forms from other sites, are tried on a running server by `check_tls` and `check_other_sites` in
`server/test/e2e_compose.py`.
