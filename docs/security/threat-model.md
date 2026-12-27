# Threat model

Version 8, 2026-12-25, after the [security review](../reports/2026-12-25-security-review.md) of 1.0.0-rc.29, whose fixes are in
1.0.0-rc.30. Every change that touches a threat updates this file.

## What we protect

| Asset | Why it matters |
|---|---|
| Firmware running on devices | A malicious update could take over a whole fleet |
| Firmware signing keys | Whoever holds them can make firmware that devices accept |
| Device credentials | They let an attacker pretend to be a device |
| Coredumps, logs and symbol files | They can hold secrets, personal data and how a product works |
| The addresses devices connect from | A home's or a vehicle's IP address can point to a person |
| Accounts and API tokens | They control releases, and show fleet data |
| Updates being available | Without them, a security fix can't reach devices |

## Attackers

- Someone on the network between a device and the server
- Someone with a device in their hands
- A device that's been taken over, or a server that has
- Someone on the internet who reaches the server
- A user who goes beyond their role
- Someone who gets a change into a dependency or a build tool

## Trust boundaries

```mermaid
flowchart LR
  subgraph build["Developer or CI"]
    key["Offline signing key"]
  end
  subgraph field["Field: untrusted"]
    dev["Device"]
  end
  subgraph server["Self-hosted server"]
    api["Device API"]
    proc["Crash decoding"]
    store["Database and backups"]
    ui["Web view and API"]
  end
  user["Users"]

  build -- "signed images and symbol files" --> ui
  dev -- "mutual TLS" --> api
  api --> proc --> store
  user --> ui --> store
```

What a device or the network sends is never trusted, not even from a device that has proved who it is: it may have been taken over. A
device doesn't trust its server with everything either.

## Firmware and updates

| Threat | What's in place | What remains |
|---|---|---|
| **T1** A breached server pushes malicious firmware | The server never holds a signing key. MCUboot checks each image's signature before it runs. The server refuses MCUboot's public development keys, and the firmware leaves updates off with one | Your key is yours to keep offline |
| **T2** An old, vulnerable image is installed again | A device refuses a lower version before it writes anything | MCUboot's hardware counters are the application's to set up |
| **T3** A bad update breaks a fleet | A new image runs on trial. It's kept once it has reached the server, and goes back by itself otherwise. Rollouts go to a cohort and a share of it, and pause after a number of failures | A device never goes back to an older version on the server's word, so a bad release needs a newer one |
| **T20** A server, or a crash loop, wears out a device, its battery or its data plan | One image is tried three times at most, and a failed update makes the next wait an hour, then longer. A crash is written to flash only when it couldn't be sent, once. One crash's upload, one answer and one check-in's logs each have a limit | A device that crashes at every start still checks in at every start |
| **T24** A server update is forged, or the updater abused | A release names every image by digest, and is signed with an Ed25519 key kept off the internet. Only a server administrator can start an update. The updater, the only part with Docker's socket, has no network, and starts nothing that a trusted key didn't sign | Docker's socket is as good as root, so the updater is kept small. A registry can't forge a release, but could hide that there's a newer one |

## Devices and the network

| Threat | What's in place | What remains |
|---|---|---|
| **T4** Someone pretends to be a device | Every device has a certificate of its own. Its identity comes only from there, over HTTPS and MQTT alike, and the broker keeps each device to its own two topics | |
| **T5** A device's key is taken out of it | It opens only that device's account, and revoking it works from the next message | The key sits in plain flash unless the hardware encrypts it. Turn on the chip's readout protection. A cellular modem that keeps keys never gives them back |
| **T6** Traffic is read or changed | TLS 1.2 and 1.3 with forward secrecy and authenticated encryption, on every port, tested. The device always checks the server's certificate. There's no way to turn either off, and no build with predictable random numbers | |
| **T21** An enrollment token leaks | It can only ask for new devices in one project. A known serial with a new key waits for approval, unless an administrator lets that one device have new keys, for eight hours. A key can hold every new device for approval too. One key adds 10,000 devices a day at most. Keys can be revoked at once | A token inside an image that others can get needs a key that waits for approval |

## What devices send

| Threat | What's in place | What remains |
|---|---|---|
| **T8** Malformed data attacks the server, or a device | Both sides check a whole message before they use any of it. Every parser of a device's or a server's data is fuzzed, the firmware's with sanitizers, in every check | |
| **T9** A crafted coredump or ELF file attacks the decoder | GDB runs in a container without a network, as a user of its own that can write nowhere, with limits on memory, processes, time and output. Nothing it starts outlives a dump, and it never runs scripts from a file | Docker's standard seccomp profile, not a narrower one |
| **T10** Secrets or personal data in coredumps and logs | A crash holds only the crashing thread's stack and registers, where Tracegale leaves no keys. Coredumps are for operators and administrators. Crashes go after 90 days, logs after 14 | Everyone in a project reads its logs, so don't log secrets. There's no way yet to leave a memory region out |
| **T11** Devices flood the server | Each device has limits of its own for check-ins, downloads, metrics and logs, and for the crashes and log records it stores in a day. 100,000 devices that reconnect at once are all served ([measured](../reports/README.md)) | Symbol files have no total limit |
| **T12** Text from a device attacks a user's browser | Pages escape everything, and a strict Content Security Policy allows no script but the server's own files | |

## People and tokens

| Threat | What's in place | What remains |
|---|---|---|
| **T13** Someone goes beyond their role, or into another project | Every route states who may use it, and a test tries each as every role. Every query names its project. A build's symbol file belongs to its project, even when two projects upload the same build | |
| **T14** An account, a session or a token is stolen | Passwords are hashed with Argon2id, and common ones refused. Ten wrong ones lock an account for 15 minutes, wherever they're tried. Session cookies can't be set by another site on the same domain, and requests that come from other sites are refused. Single sign-on lasts 12 hours at most. Tokens are stored as hashes, and shown once. An API token does only what it was made for, in the projects it was made for, and ends after 90 days unless someone chose otherwise | Password accounts have no second factor: use single sign-on for that. An API token may be made with full access to an area and without an end, and those from before 1.0.0-rc.40 have both |
| **T22** A CI job's deploy token leaks | It uploads images signed with a registered key, and symbol files, and sees and starts rollouts only for the cohorts it names. It expires, and the CI script gives it to no other address | Keep the CI's signing key apart from your products' |
| **T23** Another service's token leaks | It manages organizations, projects and members, reads no fleet, and can delete nothing that has a device | It can make an administrator's account, so guard it like a password |

## Running a server

| Threat | What's in place | What remains |
|---|---|---|
| **T15** A backup leaks | Encrypted to a key that the server doesn't hold, before anything reaches a disk. A restore is tested in every local check | Keep the key and the backups somewhere else |
| **T25** A restore brings back what was revoked since the backup, or an update that was stopped | Every rollout waits until someone resumes it, and all logins end. Devices that the backup doesn't know stay out until an administrator takes them back. `restore.sh` says what's left to do | Revoke again what was revoked since: devices, tokens and accounts |
| **T26** A wrong clock deletes records, or shuts devices out | With a clock that's more than a week off, nothing is deleted for its age for a day, and the overview says so. What the server signs is good from two days before | Keep the machine on network time |
| **T27** The server is used to reach other places, or to carry its keys away | Its network leads nowhere. Email and sign-ons leave through a container of their own, which has none of the server's keys. It connects to your sign-on provider, and for email to the SMTP server that a server administrator set up, on the ports that such servers use. The SMTP password is encrypted in the database, and goes to no other server | With email set up, whoever takes over the server itself could send an email with what it knows. An alert's emails say which device has what trouble, to whoever an operator names. The audit log has who that is |
| **T16** A server is set up badly, or left out of date | No default passwords, a one-time code for the first account, and the administrators' port on this machine only. The server warns about missing backups, a full disk and a proxy that's trusted too widely. Each service runs with only the rights it needs | A server run from the source isn't told about newer versions |

## The project itself

| Threat | What's in place | What remains |
|---|---|---|
| **T17** A dependency or a tool is taken over | Everything is pinned, by commit, digest or checksum, and scanned for known vulnerabilities at every server change. Each image has a list of its parts. [How updates are taken](dependency-updates.md) | Python packages that only build and test aren't pinned by hash |
| **T18** History is changed, or a secret committed | Checks on both, before and after a push, and a mirror | |
| **T19** Code comes from an incompatible licence | Every file states its licence, which is checked | No check can recognise copied code |

T7 was about a Bluetooth gateway, which was dropped. Its number stays unused.
