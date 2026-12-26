# Put your own dashboards together
<!-- order: 9 -->
<!-- icon: lucide/layout-dashboard -->
<!-- summary: One page with the charts you want to see together, for everyone in the project. -->

A dashboard has only what you put on it: your pumps' batteries, their crashes, and nothing else.

![A dashboard for pump stations: their batteries, how often the pumps started, and the devices with the weakest batteries.](images/board.png)

## Make one

1. Open **Dashboards**, then **New dashboard**, and give it a name.
2. Start with the fleet's health, or with nothing.
3. Click **Add a chart**, and choose what it shows.

   ![Everything a chart can show, beside the dashboard.](images/board-add.png)

4. Choose how it's drawn, and whose data it is.

   ![The form for a chart of battery voltage.](images/board-chart.png)

5. Move charts with **Earlier** and **Later**, then click **Done**.

Drag a chart to see earlier times, and hold **Ctrl** and scroll to zoom. All of them move together.

## Add a chart you already see

Every chart on the **Metrics** pages has a button at its top right that puts it on a dashboard. On a device's page, the chart is about that device.

![The button on a chart of the Metrics page.](images/board-pin.png)

## What a chart can show

| Show | Drawn as |
|---|---|
| **A gauge**, such as a voltage | The average with the lowest and highest, only the lowest, only the highest, by firmware, or by cohort |
| **A counter**, such as pump starts | The total, by firmware, or by cohort |
| **A list of devices** | The ten whose last value is the lowest, or the highest |
| **The fleet** | Devices online, crashes, updates, firmware versions, log records |

Each is about the whole fleet, one cohort, or up to four devices, with a line for each.

> [!TIP]
> **An average hides the one device with an empty battery.** Choose **Lowest**, or the list of devices with the lowest value.

<details>
<summary>Who can see it?</summary>

Everyone in the project. Operators and administrators can change it.

</details>

<details>
<summary>Why does a chart of a cohort start so late?</summary>

Cohorts are counted since your server runs 1.0.0-rc.35. What devices reported before counts as "No cohort".

</details>

<details>
<summary>Can I copy a dashboard to another project?</summary>

Yes, with the API: read it from one project, and send it to the other. The devices in it have to be in the other project too.

</details>

Next: [Get an email when something's wrong](14-alerts.md).
