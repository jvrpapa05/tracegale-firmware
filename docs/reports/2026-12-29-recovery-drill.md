# The project comes back on an empty machine

**Headline:** Tracegale itself was brought back on an empty computer from its second copy, in about four minutes of commands: the whole
history, the notes on every decision, the checks, the documentation, and a running server built from source. The first round found four
things that its recovery guide or its scripts lacked. They're mended, and the second round followed the corrected guide word for word.

## What was tested

If the machine that Tracegale is developed on were lost, could someone go on from the copies alone? A guide said how, but nobody had followed
it on an empty machine. So the test did, in two rounds:

1. **The guide as it was,** with a new clone of the project's second copy, which is kept with another provider than the first. Whatever was
   missing was written down and mended.
2. **The corrected guide,** on another empty machine. The commands were taken out of the guide by a script and run as they stand there.

## The setup

- **The empty machines:** containers with Ubuntu 24.04 and systemd, with nothing of the project on them: no Git, Python or Docker. They ran on
  [the test machine](README.md), beside other tests.
- **The version:** 1.0.0's commit in the first round, and the one with the corrections in the second.

## Results

| Step of the corrected guide | Result | Time |
|---|---|---|
| Install the packages | Passed | 62 s |
| Install Docker | Passed | 17 s |
| The quick checks: history, licences, secrets, scripts, the API's promises, the protocol | Passed | 21 s |
| Build the documentation, 141 pages | Failed once, then passed | 54 s |
| Build the server from source, and start it | Passed: all six containers healthy, and the first-time setup page opens | 82 s |

The clone took 19 seconds, and had the same commits and tags as the first copy.

### What was missing

| Found | Now |
|---|---|
| The guide didn't name the packages that the checks need | It does, and ends with a check that everything works |
| The licence check needs a part that most machines happen to have, and an empty one doesn't | The script installs it |
| The documentation failed once without a word, probably while it downloaded a browser | The download is tried three times, and a failure says what went wrong |
| The guide didn't say what no copy has, such as the key that signs releases | A table says what it is, where it goes, and what to do if it's lost |

## What it doesn't show

- **The logins.** Signing in to the two providers needs their owner, so the clone was made on the test machine and put on the empty one.
- **A server's own data.** That's what its encrypted backups are for. They're restored in each full check, on the same machine. A restore on
  a second real machine hasn't been tried.
- **The full check** on every Zephyr version, which takes hours. It needs more packages, which the project's front page lists.
- **A real computer.** A container has its own system and programs, but shares the kernel.

## How to repeat it

On an empty Ubuntu 24.04, with a clone of the project, run the commands of its recovery guide in order. The result of each is in
[`data/2026-12-29-recovery-drill/`](data/2026-12-29-recovery-drill/).
