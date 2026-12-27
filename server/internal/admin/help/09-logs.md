# Read your devices' logs
<!-- order: 11 -->
<!-- icon: lucide/scroll-text -->
<!-- summary: Search what your devices logged, including what they logged while they couldn't reach the server. -->

Tracegale sends what your firmware logs with Zephyr's `LOG_INF()`, `LOG_WRN()` and `LOG_ERR()`, so you can read it without a cable.

## Turn it on

```ini
CONFIG_LOG=y
```

That's all. Info, warnings and errors are kept in 2 KB of RAM, and sent with each check-in. If it fills up first, the oldest go, and the server says how many were lost.

> [!CAUTION]
> **Read your existing log lines first.** Everyone with an account can read what's sent, and firmware that only ever logged to a cable often logs message texts, or a URL with an access token.

| To keep something back | Do this |
|---|---|
| One line | Remove it |
| A whole module | Name it in `CONFIG_TRACEGALE_LOGS_EXCLUDE` |
| Everything but warnings and errors | `CONFIG_TRACEGALE_LOGS_LEVEL=2` |

## Name your modules

Each record shows which part of the firmware logged it. Register a part's name in one of its files, and declare it in the others:

```c
LOG_MODULE_REGISTER(pump);  /* in one file, such as pump.c */
LOG_MODULE_DECLARE(pump);   /* in every other file of the same part, such as pump_uart.c */
```

Both take a level too, such as `LOG_MODULE_DECLARE(pump, LOG_LEVEL_WRN)` for warnings and errors only. Give the same level in every file of a part. Without one, it's `CONFIG_LOG_DEFAULT_LEVEL`.

If two files register the same name, the build ends with "multiple definition".

## Search

Open **Logs**. Search for any part of a message, and choose a level, a device and a period.

![The Logs page, searched for one device's warnings and errors.](images/logs.png)

| Column | Meaning |
|---|---|
| **Time** | When the device logged it. **(arrived)** means that the device couldn't say, so it's when the server got it |
| **Module** | The part of the firmware, by the name it registered |

## One device

A device's page lists what it logged, by day, with its check-ins, crashes and updates between, so you can see which records came in with which check-in. Check-ins with nothing between them are one row. **Show more** at its end goes further back.

| Row | Time from |
|---|---|
| A record | The device's clock |
| **Checked in** | The server's clock, when the check-in arrived |

**All logs** finds older records.

![What a device did today: logs, check-ins and a crash.](images/device-logs.png)

## What a check-in brought

Choose **Checked in** on a row. Its details open beside the list:

| Section | What it shows |
|---|---|
| **What the device sent** | Its firmware version, hardware, build and last restart, exactly as they arrived |
| **Changed since the check-in before** | Such as a new firmware version, or another reason for the last restart |
| **Came with it** | The crashes, metric reports and log records that followed it, and the latest step of an update |

![A check-in's details, beside the device's logs.](images/check-in-panel.png)

A record's time opens that record, with the ones just before and after it.

<details>
<summary>How long are logs kept?</summary>

For 14 days, and at most 10,000 records a day from each device. The rest are dropped, and the server's log says so. What a device sent in each check-in is kept for 14 days too, and the check-in itself for 90. Your administrator can change them all.

</details>

Next: [Manage members and projects](10-accounts.md).
