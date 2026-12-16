---
icon: lucide/workflow
description: The two halves of Tracegale, and what happens between them.
---

# How it works

A small module in your firmware talks to a server you run, over your application's own network connection.

`CONFIG_TRACEGALE=y`
:   Adds crash reports, metrics, logs and, with MCUboot, updates. You can turn each one off.

Check-in
:   Once an hour, the device connects, sends what it has, asks for updates, and disconnects.

Certificate
:   Each device proves who it is with its own. No password is shared, so a lost device puts only itself at risk.

Signature
:   You sign firmware with your own key, offline. The device's bootloader checks it. The server never can sign anything.

<!-- include: docs/protocol/README.md#how-it-fits-together -->

## Learn more

- [The protocol](../reference/protocol/index.md): every message.
- [Firmware reference](../reference/firmware/index.md): every option, and what it costs.
- [Server reference](../reference/server/index.md): settings, the API, backups and monitoring.
