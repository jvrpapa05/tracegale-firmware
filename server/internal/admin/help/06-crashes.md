# Read crashes and issues
<!-- order: 6 -->
<!-- icon: lucide/bug -->
<!-- summary: Find what's crashing, on how many devices, and where in your code. -->

## Issues

An issue is a group of crashes with the same cause: the same reason, in the same functions. **Issues** lists them, newest first.

![Issues, each with its crash and device counts.](images/issues.png)

Open one to see how many devices it affects, and since when.

![An issue's impact: crashes, devices, and when it was first and last seen.](images/issue.png)

**Builds** shows which firmware it happens in. If your newest build isn't there, your fix probably worked.

![The builds an issue occurs in.](images/issue-builds.png)

## A crash's backtrace

The functions that were running, newest first. **Your own code is in bold**, with a blue edge. Zephyr's and other modules' code is dimmed.

![A backtrace. The crash happened in the first frame, called from the ones below it.](images/crash-backtrace.png)

> [!TIP]
> Start at the first bold line: the cause is usually there. Hover over a file to see its full path.

## Crashes that wait

![A crash waiting for its symbol file.](images/crash-waiting.png)

| Status | Meaning |
|---|---|
| **Decoded** | It has a backtrace, and belongs to an issue |
| **Decoding** | In progress, or being tried again |
| **Waiting for symbols** | Upload its build's ELF file, and it's decoded straight away |
| **Not decoded** | It can't be, for the reason shown |

**Not decoded yet**, below the list of issues, says what to do about each.

> [!WARNING]
> **A crash holds part of the device's memory,** which can include secrets. Only operators and administrators can download it.

Next: [Update your devices](07-updates.md).
