# Reach Tracegale from outside
<!-- order: 13 -->
<!-- icon: lucide/globe -->
<!-- summary: Put Tracegale behind a reverse proxy such as Pangolin, for people and devices away from your network. -->

Devices and people come in through a reverse proxy, in two different ways:

| Port | For | Proxy it as |
|---|---|---|
| 8443, and 8883 for MQTT | Devices | **Raw TCP, passed straight through** |
| 8444 | People | Normal HTTPS, without verifying Tracegale's certificate |

> [!CAUTION]
> **Never end TLS on a device port.** The proxy would hide each device's certificate, and every device would be refused.

## Set up the server

1. In `server/.env`:

```ini
TRACEGALE_SERVER_NAMES=tracegale.example.com,192.168.1.10
TRACEGALE_ADMIN_BIND=192.168.1.10
TRACEGALE_TRUSTED_PROXY=192.168.1.20/32
```

2. Restart:

```sh
docker compose up -d --wait && docker compose restart nginx
```

| Setting | Value |
|---|---|
| `TRACEGALE_SERVER_NAMES` | The public name first, because devices check it |
| `TRACEGALE_ADMIN_BIND` | The server's address on your network, which the proxy reaches |
| `TRACEGALE_TRUSTED_PROXY` | The proxy's address. Without it, everyone seems to come from the proxy, and shares one login limit |

## With Pangolin

1. Add a **raw TCP** resource for port 8443, and one for 8883 if devices use MQTT.
2. Add an **HTTPS** resource for port 8444.
3. If you put Pangolin's sign-on in front, let `/api/` through without it, so that build machines can upload with their tokens.

> With Pangolin's sign-on, people log in twice: at Pangolin, then at Tracegale.

Next: [Back up, and keep a copy elsewhere](15-backups.md).
