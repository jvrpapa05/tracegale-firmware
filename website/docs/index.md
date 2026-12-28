---
icon: lucide/house
description: "Source-available, self-hosted fleet management for Zephyr devices: crash reports, over-the-air updates, metrics and logs."
hide:
  - navigation
  - toc
---

# From a crash in the field to a fix on the device { .hero-title }

<div class="hero" markdown>
<div markdown>

<p class="hero-lead">Source-available, self-hosted fleet management for Zephyr devices: crash reports, over-the-air updates, metrics and logs.</p>

Firmware and server. One line of Kconfig turns it on; updates install through MCUboot.

``` ini title="prj.conf"
CONFIG_TRACEGALE=y
```

[Get started](get-started/index.md){ .md-button .md-button--primary } [How it works](concepts/how-it-works.md){ .md-button }

</div>

![Tracegale's Overview: devices online, crashes, and charts by day.](assets/help/overview.png){ .hero-shot }

</div>

<div class="grid cards" markdown>

-   :lucide-bug:{ .lg .middle } **See why it crashed**

    ---

    Every crash becomes a backtrace with your functions, files and lines. Crashes with the same cause become one issue.

    [Read crashes and issues](get-started/crashes.md)

-   :lucide-refresh-cw:{ .lg .middle } **Update without fear**

    ---

    Send signed firmware to a few devices first. A bad image goes back by itself.

    [Update your devices](guides/updates.md)

-   :lucide-chart-line:{ .lg .middle } **Watch the whole fleet**

    ---

    Memory, CPU, network and your own values, and logs you can search, even from while a device was offline.

    [Watch your fleet's metrics](guides/metrics.md)

-   :lucide-server:{ .lg .middle } **Keep it yours**

    ---

    One Docker Compose stack on your own machine. Your signing keys never touch it.

    [Install the server](get-started/install.md)

</div>

## Built for real fleets

<div class="grid cards stats" markdown>

-   **1,000,000**{ .stat }

    devices on one desktop-class machine, checking in every hour. [Report](reports/2026-11-15-load-1m.md)

-   **1,642 of 1,662**{ .stat }

    board configurations in Zephyr v4.5 build with the one line. [Boards](boards.md)

-   **600 million**{ .stat }

    hostile inputs, and no crash. [Report](reports/2026-11-15-fuzzing.md)

</div>

| Works with | |
|---|---|
| **Zephyr** | v4.5, v4.4, v4.3, v4.2, v4.1 and v3.7 LTS |
| **nRF Connect SDK** | v3.4, v3.3, v3.1, v3.0 and v2.9 |
| **Links** | Ethernet, Wi-Fi and cellular, over HTTPS or MQTT |

??? info "Licences"

    The firmware module is open source, under Apache-2.0, so it can go into closed products. The server is source-available: free for
    noncommercial use and for small companies (fewer than 10 people and less than 3,000,000 Philippine pesos of revenue a year). Bigger companies can try it for a month. After that they buy a licence, and so does anyone who wants to resell it: vince@innotech.ph. Copyright 2026
    PHITES Embedded Research and Development on Engineering.
