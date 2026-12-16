---
icon: lucide/server
description: One Linux machine with Docker, and about ten minutes.
---

# Install the server

You need one Linux machine with [Docker and Docker Compose](https://docs.docker.com/engine/install/), and about ten minutes.

| | Recommended, for up to a few thousand devices[^size] |
|---|---|
| **CPU** | 2 cores, x86-64 |
| **Memory** | 2 GB |
| **Disk** | 20 GB SSD |
| **Address** | A name or IP address that your devices can reach, such as `fleet.example.com` |

[^size]: An estimate, from measurements on larger machines. See [sizes for other fleets](../reference/server/what-machine-it-needs.md).

## Start it

1. Get Tracegale's server, and go into its `server` folder.

    !!! info "Early access"

        The server will be open source once it's proven on real hardware. Until then, developers and hobbyists can ask for
        it: open an issue titled "Early access" in the
        [firmware repository](https://github.com/jvrpapa05/tracegale-firmware/issues).

2. Start it, with the address your devices will use:

    ``` sh
    TRACEGALE_SERVER_NAMES=fleet.example.com docker compose up -d --wait # (1)!
    ```

    1.  Several names are separated by commas. New devices are told to use the first.

    The first start takes a few minutes, because it builds the server.

3. Get the one-time setup code:

    ``` sh
    docker compose exec server /tracegale setup-code
    ```

4. On the same machine, open `https://localhost:8444`, enter the code, and create your account.

!!! success "It worked if"

    You see the **Overview**, with no devices yet.

??? question "Why does the browser warn about the certificate?"

    The server makes its own. Continue to the site. A [reverse proxy](../guides/remote-access.md) can give it a public one.

??? question "How do I open it from another computer?"

    It answers only on the server itself until you choose otherwise. Set `TRACEGALE_ADMIN_BIND` to the server's address, and
    run `docker compose up -d`. From outside your network, use a [reverse proxy](../guides/remote-access.md).

## The ports

| Port | For | Open to |
|---|---|---|
| **8443** | Devices, over HTTPS | The network |
| **8883** | Devices, over MQTT | The network |
| **8444** | The web view and the API | This machine only |

## Before you add real devices

- [ ] [Back it up](../reference/server/back-up.md): the server holds the keys that every device trusts
- [ ] Know how to [upgrade](../reference/server/upgrade.md) it

[Next: Getting started](getting-started.md){ .md-button .md-button--primary }
