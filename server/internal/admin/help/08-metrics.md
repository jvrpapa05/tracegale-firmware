# Watch your fleet's metrics
<!-- order: 8 -->
<!-- icon: lucide/chart-line -->
<!-- summary: See memory, CPU, network use and your own values, for one device or the whole fleet. -->

Devices send what they measured with each check-in.

## What devices report

| Metric | What it tells you | Your application needs |
|---|---|---|
| Free heap, and lowest free heap | Whether memory runs short, or leaks | |
| Least unused stack | Whether a thread came close to overflowing | |
| Failed check-ins, and check-in time | How well the device reaches the server | |
| Uptime | When it last restarted | |
| CPU load | How busy the device was | `CONFIG_THREAD_RUNTIME_STATS=y` |
| Data sent and received | How much data it uses | `CONFIG_NET_STATISTICS_USER_API=y` |

## Add your own

```c
TRACEGALE_METRIC_GAUGE_DEFINE(battery_mv);
TRACEGALE_METRIC_COUNTER_DEFINE(door_opened);

TRACEGALE_METRIC_SET(battery_mv, 3712);
TRACEGALE_METRIC_ADD(door_opened, 1);
```

| Kind | For | The chart shows |
|---|---|---|
| **Gauge** | A reading, such as a voltage | Each reading |
| **Counter** | Something that adds up, such as how often a door opened | The total for each hour or day |

Names are letters, digits and `_`, up to 32 of them.

## One device

Open a device, then **Metrics**. Point at a chart to read its values, or open them as a table with the button at its top right.

![A device's metrics for the last 7 days.](images/device-metrics.png)

**Drag** a chart to see earlier times. To zoom, hold **Ctrl** and scroll, or use two fingers. All charts on the page move together.

A gap means that the device was off, or couldn't reach the server.

To read every value of one report, open the check-in it came with, on the device's page.

## The whole fleet

**Metrics** in the sidebar shows every metric across all devices. A line is the fleet's average, and the band around it runs from the lowest value to the highest. A column is the fleet's total.

![The fleet's metrics for the last 7 days.](images/metrics.png)

Open a metric's name to compare firmware versions.

![Free heap by firmware version. The release candidate has less free memory than the others.](images/metric-versions.png)

> [!TIP]
> **Keep this page open during a rollout.** A release that uses more memory or CPU shows here first.

<details>
<summary>How long are metrics kept?</summary>

Each device's for 30 days, and the fleet's hourly figures for 400. A fleet can have 1,000 different names; values of any more are dropped, and the server's log says so. Your administrator can change all three.

</details>

<details>
<summary>How exact are counters?</summary>

They're estimates. If the server's reply is lost, the device sends the same values again, and they're counted twice.

</details>

Next: [Put your own dashboards together](13-dashboards.md).
