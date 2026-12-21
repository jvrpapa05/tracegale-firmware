# Read your devices' logs
<!-- order: 9 -->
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

## Search

Open **Logs**. Search for any part of a message, and choose a level, a device and a period.

![The Logs page, searched for one device's warnings and errors.](images/logs.png)

| Column | Meaning |
|---|---|
| **Time** | When the device logged it. **(arrived)** means that the device couldn't say, so it's when the server got it |
| **Module** | The part of the firmware, from its `LOG_MODULE_REGISTER()` |

## One device

A device's overview shows its ten latest records. Its **Logs** tab shows more, with its check-ins between them, so you can see which records came in with which check-in and spot a device that has gone quiet:

| Row | Time from |
|---|---|
| A record | The device's clock |
| **Check-in** | The server's clock, when the check-in arrived. It says how long after the one before it came, and its check-in ID: the number the device gave it, which its status and the server's log show too |

**Search this device's logs** finds older records.

![A device's Logs tab, with its check-ins.](images/device-logs.png)

<details>
<summary>How long are logs kept?</summary>

For 14 days, and at most 10,000 records a day from each device. The rest are dropped, and the server's log says so. Your administrator can change both.

</details>

Next: [Manage members and projects](10-accounts.md).
