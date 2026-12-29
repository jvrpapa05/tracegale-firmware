# API
<!-- Written by scripts/api_docs.py from openapi.json. Change that file, then run the script. -->

Everything here is for your own programs: a customer portal, a build machine, a dashboard. Each call follows the same roles as the web
app, and each change is in the audit log.

[Download the OpenAPI file](https://raw.githubusercontent.com/jvrpapa05/tracegale-firmware/main/docs/server/openapi.json) to generate a
client, or to try the calls in a tool such as Postman.

> [!NOTE]
> Every 1.x release only adds to the API: a call or a field that's here stays until 2.0.

## Start here
<!-- icon: lucide/play -->
<!-- summary: Which token to use, a first call, and what every call has in common. -->

### 1. Choose a token

| Token | For | Where to make it |
|---|---|---|
| **Service token**, `tgv_…` | Another service that signs up and manages customers | **Organizations**, **Service tokens**, as a server administrator |
| **Deploy token**, `tgd_…` | A build machine that uploads and rolls out firmware | **Updates**, **Deploy tokens**, as an administrator |
| **API token**, `tg_…` | Everything else. You choose what it may read and change, and it never does more than its account can | Your account page |

> [!WARNING]
> Keep tokens in a secret store, never in a repository or a browser. A service token can't read a fleet, but it can make an account that
> can, so guard it like a server administrator's password.

### 2. Make a call

Send the token as a bearer token:

```bash
curl -H "Authorization: Bearer $TOKEN" https://fleet.example.com/api/v1/projects
```

For a server with its own certificate, add `--cacert server-ca.pem`.

`https://fleet.example.com` stands for wherever your programs reach the server's admin side: port 8444 of the server itself, or a
public name behind a reverse proxy, often on port 443. Any address that reaches it will do. A login gate in front of it, such as
Pangolin, answers with its own sign-in page instead; let requests with an `Authorization` header through.

### 3. Name the project

Most calls work in one project. Name it by its slug, the short name you chose:

```bash
curl -H "Authorization: Bearer $TOKEN" "https://fleet.example.com/api/v1/devices?project=acme-pumps"
```

An account that can see only one project may leave it out.

### Answers

| Status | Meaning |
|---|---|
| 200, 201 | Done. The answer is JSON |
| 204 | Done. There's nothing to say |
| 400 | Something in the call is wrong |
| 401 | The token is mistyped, revoked or expired |
| 403 | The token may not do this |
| 404 | It isn't there, or it's in another project |
| 409 | It can't be done as things are. The call's own table says why |
| 503 | The server's database isn't answering. Try again in a moment |

A refusal says why, in words: `{"error": "no such device"}`. Times are UTC.

## Sign up a customer
<!-- icon: lucide/handshake -->
<!-- summary: The whole flow for a customer portal, from sign-up to removal. -->

With a service token in `$TOKEN` and the server's address in `$SERVER`:

1. Make the organization and its first project. Choose a slug you can find again, such as your customer number.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/organizations" \
  -d '{"name": "Acme", "project": {"name": "Pumps", "slug": "acme-pumps"}}'
```

2. Add the customer's first administrator. The answer has a temporary password, shown only this once.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/members?project=acme-pumps" \
  -d '{"username": "ana", "role": "admin"}'
```

3. Send them the password safely. They log in, choose their own, and see only their organization.

> [!TIP]
> If you get no answer, send the call again. A 409 says the name, slug or username is taken, so nothing is made twice.

If the answer with the password is lost, the account still exists. Run `docker compose exec server /tracegale reset-password <username>`
on the server for a new temporary password.

To remove a customer, revoke and delete their devices, then [delete the organization](#delete-an-organization). An organization with
devices can't be deleted, so a mistake can't take a fleet with it. A service token can't delete devices: their administrator does, or
you do with an account's API token.

## Organizations
<!-- icon: lucide/building-2 -->
<!-- summary: Sign up, rename and remove customers. -->

| Call | What it does |
|---|---|
| `GET /api/v1/organizations` | [List organizations](#list-organizations) |
| `POST /api/v1/organizations` | [Add an organization](#add-an-organization) |
| `POST /api/v1/organizations/{id}/name` | [Rename an organization](#rename-an-organization) |
| `PUT /api/v1/organizations/{id}/limits` | [Set an organization's limits](#set-an-organizations-limits) |
| `DELETE /api/v1/organizations/{id}` | [Delete an organization](#delete-an-organization) |

### List organizations

`GET /api/v1/organizations`

The ones the account is in. A server administrator and a service token get them all.

**Needs:** Any account, or a service token. An API token needs `settings:read`, for all projects.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/organizations"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "organizations": [
    {
      "id": 2,
      "name": "Acme",
      "limits": {
        "devices": 100,
        "members": 5,
        "projects": null,
        "storage_mb": 500
      },
      "usage": {
        "devices": 87,
        "members": 3,
        "projects": 1,
        "storage_bytes": 214958080
      },
      "projects": [
        {
          "id": 4,
          "organization_id": 2,
          "organization": "Acme",
          "name": "Pumps",
          "slug": "acme-pumps",
          "role": "admin"
        }
      ]
    }
  ]
}
```

</details>

### Add an organization

`POST /api/v1/organizations`

Its first project is made with it. You choose the slug, so it can be your own reference for the customer. It never changes.

**Needs:** Server administrator, or a service token. An API token needs `settings:write`, for all projects.

**Send:** `name`, `project`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/organizations" \
  -d '{"name": "Acme", "project": {"name": "Pumps", "slug": "acme-pumps"}}'
```

<details>
<summary>The answer, 201</summary>

```json
{
  "organization": {
    "id": 2,
    "name": "Acme",
    "limits": {
      "devices": 100,
      "members": 5,
      "projects": null,
      "storage_mb": 500
    },
    "usage": {
      "devices": 87,
      "members": 3,
      "projects": 1,
      "storage_bytes": 214958080
    },
    "projects": [
      {
        "id": 4,
        "organization_id": 2,
        "organization": "Acme",
        "name": "Pumps",
        "slug": "acme-pumps",
        "role": "admin"
      }
    ]
  }
}
```

</details>

| Status | When |
|---|---|
| 409 | The name or the slug is taken. Nothing was made |

### Rename an organization

`POST /api/v1/organizations/{id}/name`

**Needs:** Server administrator, or a service token. An API token needs `settings:write`, for all projects.

**Send:** `name`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/organizations/<id>/name" \
  -d '{"name": "Acme Ltd"}'
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Not found |
| 409 | The name is taken |

### Set an organization's limits

`PUT /api/v1/organizations/{id}/limits`

All of them at once: one that's `null` or left out is no limit. What's there already stays, also when it's more. Whatever would go over a limit is refused with 409: a device, a member, a project, a release or a symbol file. A device that enrolls is told to come back in an hour.

**Needs:** Server administrator, or a service token. An API token needs `settings:write`, for all projects.

```bash
curl -X PUT -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/organizations/<id>/limits" \
  -d '{"devices": 100, "members": 5, "projects": null, "storage_mb": 500}'
```

<details>
<summary>The answer, 200</summary>

```json
{
  "organization": {
    "id": 2,
    "name": "Acme",
    "limits": {
      "devices": 100,
      "members": 5,
      "projects": null,
      "storage_mb": 500
    },
    "usage": {
      "devices": 87,
      "members": 3,
      "projects": 1,
      "storage_bytes": 214958080
    }
  }
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

### Delete an organization

`DELETE /api/v1/organizations/{id}`

Its projects go with it. Its members' accounts stay. This can't be undone.

**Needs:** Server administrator, or a service token. An API token needs `settings:write`, for all projects.

```bash
curl -X DELETE -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/organizations/<id>"
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Not found |
| 409 | It still has devices, or it's the only organization |

## Projects
<!-- icon: lucide/folder -->
<!-- summary: A fleet each, inside an organization. -->

| Call | What it does |
|---|---|
| `GET /api/v1/projects` | [List projects](#list-projects) |
| `POST /api/v1/projects` | [Add a project](#add-a-project) |
| `POST /api/v1/projects/{project}/name` | [Rename a project](#rename-a-project) |
| `DELETE /api/v1/projects/{project}` | [Delete a project](#delete-a-project) |

### List projects

`GET /api/v1/projects`

Those the account can work in, with its role in each. A service token gets them all, with no role.

**Needs:** Any account, or a service token.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/projects"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "projects": [
    {
      "id": 4,
      "organization_id": 2,
      "organization": "Acme",
      "name": "Pumps",
      "slug": "acme-pumps",
      "role": "admin"
    }
  ]
}
```

</details>

### Add a project

`POST /api/v1/projects`

It's added to the organization of the project named in `?project=`.

**Needs:** Administrator, or a service token. An API token needs `settings:write`, for all projects.

**Send:** `name`, `slug`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/projects?project=acme-pumps" \
  -d '{"name": "Valves", "slug": "acme-valves"}'
```

<details>
<summary>The answer, 201</summary>

```json
{
  "project": {
    "id": 5,
    "organization_id": 2,
    "organization": "Acme",
    "name": "Valves",
    "slug": "acme-valves",
    "role": "admin"
  }
}
```

</details>

| Status | When |
|---|---|
| 409 | The name or the slug is taken |

### Rename a project

`POST /api/v1/projects/{project}/name`

`{project}` is the slug, which stays the same.

**Needs:** Administrator, or a service token. An API token needs `settings:write`.

**Send:** `name`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/projects/acme-pumps/name" \
  -d '{"name": "Big pumps"}'
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 409 | The name is taken |

### Delete a project

`DELETE /api/v1/projects/{project}`

Its releases, keys, tokens, symbol files, issues and metrics go with it. This can't be undone.

**Needs:** Administrator, or a service token. An API token needs `settings:write`.

```bash
curl -X DELETE -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/projects/acme-pumps"
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 409 | It still has devices, or it's the organization's only project |

## Members and accounts
<!-- icon: lucide/users -->
<!-- summary: Who can work in an organization, and as what. -->

| Call | What it does |
|---|---|
| `GET /api/v1/members` | [List members](#list-members) |
| `POST /api/v1/members` | [Add someone new](#add-someone-new) |
| `POST /api/v1/members/{id}/role` | [Set a member's role](#set-a-members-role) |
| `DELETE /api/v1/members/{id}` | [Remove a member](#remove-a-member) |
| `GET /api/v1/accounts` | [List every account](#list-every-account) |
| `POST /api/v1/accounts/{id}/disable` | [Disable an account](#disable-an-account) |

### List members

`GET /api/v1/members`

Members belong to an organization: the one the project in `?project=` is in.

**Needs:** Administrator, or a service token. An API token needs `settings:read`, for all projects.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/members?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "organization": "Acme",
  "members": [
    {
      "user_id": 12,
      "username": "ana",
      "role": "operator"
    }
  ]
}
```

</details>

### Add someone new

`POST /api/v1/members`

Makes an account. `role` is `viewer`, `operator` or `admin`. They choose their own password when they first log in.

**Needs:** Administrator, or a service token. An API token needs `settings:write`, for all projects.

**Send:** `username`, `role`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/members?project=acme-pumps" \
  -d '{"username": "ana", "role": "operator"}'
```

<details>
<summary>The answer, 201</summary>

```json
{
  "member": {
    "user_id": 12,
    "username": "ana",
    "role": "operator"
  },
  "temporary_password": "shown-only-this-once"
}
```

</details>

| Status | When |
|---|---|
| 409 | The username is taken |

### Set a member's role

`POST /api/v1/members/{id}/role`

A server administrator or a service token can also use this to add an account that's already in another organization.

**Needs:** Administrator, or a service token. An API token needs `settings:write`, for all projects.

**Send:** `role`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/members/<id>/role?project=acme-pumps" \
  -d '{"role": "viewer"}'
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 403 | A service token can't change a server administrator |
| 404 | Not found |
| 409 | It's the token's own account |

### Remove a member

`DELETE /api/v1/members/{id}`

From this organization only. The account stays.

**Needs:** Administrator, or a service token. An API token needs `settings:write`, for all projects.

```bash
curl -X DELETE -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/members/<id>?project=acme-pumps"
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 403 | A service token can't remove a server administrator |
| 404 | Not found |
| 409 | It's the token's own account |

### List every account

`GET /api/v1/accounts`

**Needs:** Server administrator. An API token needs `settings:read`, for all projects.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/accounts"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "accounts": [
    {
      "id": 12,
      "username": "ana",
      "server_admin": false,
      "created_at": "2026-12-17T01:30:00Z",
      "last_login_at": "2026-12-17T01:30:00Z",
      "disabled_at": null
    }
  ]
}
```

</details>

### Disable an account

`POST /api/v1/accounts/{id}/disable`

It's logged out, and its API tokens stop.

**Needs:** Server administrator. An API token needs `settings:write`, for all projects.

```bash
curl -X POST -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/accounts/<id>/disable"
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Not found |
| 409 | It's the token's own account, or the last server administrator |

## Devices
<!-- icon: lucide/cpu -->
<!-- summary: Add, list, rename, approve, revoke and delete devices. -->

| Call | What it does |
|---|---|
| `GET /api/v1/devices` | [List devices](#list-devices) |
| `POST /api/v1/devices` | [Add a device](#add-a-device) |
| `POST /api/v1/devices/{id}/name` | [Rename a device](#rename-a-device) |
| `POST /api/v1/devices/{id}/cohort` | [Set a device's cohort](#set-a-devices-cohort) |
| `POST /api/v1/devices/{id}/approve` | [Approve a device](#approve-a-device) |
| `POST /api/v1/devices/{id}/decline` | [Decline a device](#decline-a-device) |
| `POST /api/v1/devices/{id}/new-key` | [Let a device have a new key](#let-a-device-have-a-new-key) |
| `POST /api/v1/devices/{id}/revoke` | [Revoke a device](#revoke-a-device) |
| `GET /api/v1/devices/{id}` | [Get a device](#get-a-device) |
| `DELETE /api/v1/devices/{id}` | [Delete a revoked device](#delete-a-revoked-device) |
| `GET /api/v1/blocked-serials` | [List blocked serial numbers](#list-blocked-serial-numbers) |
| `DELETE /api/v1/blocked-serials/{id}` | [Allow a serial number again](#allow-a-serial-number-again) |

### List devices

`GET /api/v1/devices`

The newest first, revoked ones too, up to 1,000 at a time. When there are more, the answer has `next`: ask again with `after` set to it, until an answer has none.

**Needs:** Viewer. An API token needs `devices:read`.

| Parameter | Meaning |
|---|---|
| `limit` | How many to return, from 1 to 1,000 |
| `after` | A device's ID: the list goes on after it |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/devices?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "devices": [
    {
      "id": "dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718",
      "name": "pump 1",
      "created_at": "2026-12-17T01:30:00Z",
      "revoked_at": null,
      "last_seen_at": "2026-12-17T01:30:00Z",
      "fw_version": "1.4.0",
      "hardware": "nrf52840dk/nrf52840",
      "reset_reason": 1,
      "last_message_id": 4711,
      "cohort": "beta",
      "serial": "PUMP-0001",
      "enroll_key": "enroll-00000000000000000000000000000001",
      "waiting": false,
      "waiting_since": null,
      "approved": true,
      "new_key_until": null,
      "online": true
    }
  ]
}
```

</details>

### Add a device

`POST /api/v1/devices`

The answer holds the device's credentials. The private key is given only this once.

**Needs:** Operator. An API token needs `devices:write`.

**Send:** `name`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/devices?project=acme-pumps" \
  -d '{"name": "pump 1"}'
```

<details>
<summary>The answer, 201</summary>

```json
{
  "id": "dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718",
  "name": "pump 1",
  "host": "fleet.example.com",
  "port": 8443,
  "mqtt_port": 8883,
  "ca_der_base64": "MIIB…",
  "device_cert_der_base64": "MIIB…",
  "device_key_der_base64": "MHcC…"
}
```

</details>

### Rename a device

`POST /api/v1/devices/{id}/name`

**Needs:** Operator. An API token needs `devices:write`.

**Send:** `name`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/devices/<id>/name?project=acme-pumps" \
  -d '{"name": "pump 1"}'
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Not found |

### Set a device's cohort

`POST /api/v1/devices/{id}/cohort`

An empty name takes it out of its cohort.

**Needs:** Operator. An API token needs `devices:write`.

**Send:** `cohort`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/devices/<id>/cohort?project=acme-pumps" \
  -d '{"cohort": "beta"}'
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Not found |

### Approve a device

`POST /api/v1/devices/{id}/approve`

**Needs:** Operator. An API token needs `devices:write`.

```bash
curl -X POST -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/devices/<id>/approve?project=acme-pumps"
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Nothing waits for approval |

### Decline a device

`POST /api/v1/devices/{id}/decline`

**Needs:** Operator. An API token needs `devices:write`.

```bash
curl -X POST -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/devices/<id>/decline?project=acme-pumps"
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Nothing waits for approval |

### Let a device have a new key

`POST /api/v1/devices/{id}/new-key`

For testing, if a firmware upload erases the device's key. For eight hours the device may enroll again with a new key without approval, and any number of times. `false` ends that at once. Meanwhile, whoever has the project's enrollment token and knows this device's serial number could take its place. A device that was added by hand answers 404.

**Needs:** Administrator. An API token needs `devices:write`.

**Send:** `accept`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/devices/<id>/new-key?project=acme-pumps" \
  -d '{"accept": true}'
```

<details>
<summary>The answer, 200</summary>

```json
{
  "new_key_until": "2026-12-27T09:12:44Z"
}
```

</details>

| Status | When |
|---|---|
| 404 | No such device that enrolled |

### Revoke a device

`POST /api/v1/devices/{id}/revoke`

It's refused from its next message.

**Needs:** Operator. An API token needs `devices:write`.

```bash
curl -X POST -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/devices/<id>/revoke?project=acme-pumps"
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Not found |

### Get a device

`GET /api/v1/devices/{id}`

One device, with whether it's online, as the list gives each. Its firmware version and hardware are the device's text: treat them as untrusted.

**Needs:** Viewer. An API token needs `devices:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/devices/<id>?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "id": "dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718",
  "name": "pump 1",
  "created_at": "2026-12-17T01:30:00Z",
  "revoked_at": null,
  "last_seen_at": "2026-12-17T01:30:00Z",
  "fw_version": "1.4.0",
  "hardware": "nrf52840dk/nrf52840",
  "reset_reason": 1,
  "last_message_id": 4711,
  "cohort": "beta",
  "serial": "PUMP-0001",
  "enroll_key": "enroll-00000000000000000000000000000001",
  "waiting": false,
  "waiting_since": null,
  "approved": true,
  "new_key_until": null,
  "online": true
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

### Delete a revoked device

`DELETE /api/v1/devices/{id}`

**Needs:** Administrator. An API token needs `devices:write`.

| Parameter | Meaning |
|---|---|
| `allow_enroll` | `true` lets its serial number enroll again |

```bash
curl -X DELETE -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/devices/<id>?project=acme-pumps"
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Not found |
| 409 | Revoke it first |

### List blocked serial numbers

`GET /api/v1/blocked-serials`

Deleted devices that may not enroll again.

**Needs:** Viewer. An API token needs `devices:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/blocked-serials?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "blocked_serials": [
    {
      "id": 3,
      "serial": "PUMP-0002",
      "device_name": "pump 2",
      "blocked_at": "2026-12-17T01:30:00Z",
      "blocked_by": "ana"
    }
  ]
}
```

</details>

### Allow a serial number again

`DELETE /api/v1/blocked-serials/{id}`

**Needs:** Administrator. An API token needs `devices:write`.

```bash
curl -X DELETE -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/blocked-serials/<id>?project=acme-pumps"
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Not found |

## Enrollment keys
<!-- icon: lucide/key-round -->
<!-- summary: Keys that let devices register themselves. -->

| Call | What it does |
|---|---|
| `GET /api/v1/enrollment-keys` | [List enrollment keys](#list-enrollment-keys) |
| `POST /api/v1/enrollment-keys` | [Make an enrollment key](#make-an-enrollment-key) |
| `DELETE /api/v1/enrollment-keys/{id}` | [Delete a revoked enrollment key](#delete-a-revoked-enrollment-key) |
| `POST /api/v1/enrollment-keys/{id}/revoke` | [Revoke an enrollment key](#revoke-an-enrollment-key) |

### List enrollment keys

`GET /api/v1/enrollment-keys`

**Needs:** Viewer. An API token needs `devices:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/enrollment-keys?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "enrollment_keys": [
    {
      "id": "enroll-00000000000000000000000000000001",
      "name": "line 1",
      "approve": false,
      "created_at": "2026-12-17T01:30:00Z",
      "created_by": "ana",
      "revoked_at": null,
      "devices": 250
    }
  ]
}
```

</details>

### Make an enrollment key

`POST /api/v1/enrollment-keys`

`approve` makes each device wait for someone to approve it. The token is given only this once.

**Needs:** Operator. An API token needs `devices:write`.

**Send:** `name`, and if you like `approve`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/enrollment-keys?project=acme-pumps" \
  -d '{"name": "line 1", "approve": false}'
```

<details>
<summary>The answer, 201</summary>

```json
{
  "id": "enroll-00000000000000000000000000000001",
  "name": "line 1",
  "approve": false,
  "token": "tge_…",
  "build_file": "CONFIG_TRACEGALE_…"
}
```

</details>

### Delete a revoked enrollment key

`DELETE /api/v1/enrollment-keys/{id}`

Only a revoked key can be deleted. Devices it enrolled keep working; they no longer name it in `enroll_key`.

**Needs:** Administrator. An API token needs `devices:write`.

```bash
curl -X DELETE -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/enrollment-keys/<id>?project=acme-pumps"
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Not found |
| 409 | Revoke it first |

### Revoke an enrollment key

`POST /api/v1/enrollment-keys/{id}/revoke`

Devices it enrolled keep working.

**Needs:** Operator. An API token needs `devices:write`.

```bash
curl -X POST -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/enrollment-keys/<id>/revoke?project=acme-pumps"
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Not found |

## Releases and rollouts
<!-- icon: lucide/rocket -->
<!-- summary: Upload firmware, and send it to devices. -->

| Call | What it does |
|---|---|
| `GET /api/v1/releases` | [List releases](#list-releases) |
| `POST /api/v1/releases` | [Upload a release](#upload-a-release) |
| `GET /api/v1/releases/{id}` | [Get a release and its rollouts](#get-a-release-and-its-rollouts) |
| `DELETE /api/v1/releases/{id}` | [Delete a release](#delete-a-release) |
| `GET /api/v1/rollouts` | [List rollouts](#list-rollouts) |
| `POST /api/v1/rollouts` | [Start a rollout](#start-a-rollout) |
| `GET /api/v1/rollouts/{id}` | [Get a rollout and its devices](#get-a-rollout-and-its-devices) |
| `GET /api/v1/rollouts/{id}/devices/{device}` | [Get a device's progress in a rollout](#get-a-devices-progress-in-a-rollout) |
| `POST /api/v1/rollouts/{id}/percent` | [Change a rollout's percentage](#change-a-rollouts-percentage) |
| `POST /api/v1/rollouts/{id}/pause` | [Pause a rollout](#pause-a-rollout) |
| `POST /api/v1/rollouts/{id}/resume` | [Resume a rollout](#resume-a-rollout) |
| `POST /api/v1/rollouts/{id}/abort` | [End a rollout](#end-a-rollout) |

### List releases

`GET /api/v1/releases`

Newest first. There's no `next` on the last page.

**Needs:** Viewer, or a deploy token. An API token needs `updates:read`.

| Parameter | Meaning |
|---|---|
| `limit` | 1 to 500. 200 by default |
| `before` | The `next` of the answer before, for the page after it |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/releases?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "releases": [
    {
      "id": 7,
      "hardware": "nrf52840dk/nrf52840",
      "version": "1.4.0",
      "size": 284512,
      "signature": "ECDSA",
      "note": "Fixes the cold start",
      "uploaded_at": "2026-12-17T01:30:00Z",
      "uploaded_by": "ana",
      "signing_key_id": 1,
      "signing_key": "product key",
      "rollouts": 1,
      "live_rollouts": 1,
      "deploy_token_id": null,
      "encrypted": false,
      "sha256": "9b74c9897bac770ffc029102a200c5de11a3f7c45be0c6a8d9e1f2031425364a",
      "signature_checked": true
    }
  ],
  "next": "7"
}
```

</details>

### Upload a release

`POST /api/v1/releases`

**Needs:** Operator, or a deploy token. An API token needs `updates:write`.

| Parameter | Meaning |
|---|---|
| `hardware` | The name devices report. Required |
| `note` | Up to 200 characters |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/releases?hardware=…&project=acme-pumps" \
  --data-binary @zephyr.signed.bin
```

<details>
<summary>The answer, 201</summary>

```json
{
  "release": {
    "id": 7,
    "hardware": "nrf52840dk/nrf52840",
    "version": "1.4.0",
    "size": 284512,
    "signature": "ECDSA",
    "note": "Fixes the cold start",
    "uploaded_at": "2026-12-17T01:30:00Z",
    "uploaded_by": "ana",
    "signing_key_id": 1,
    "signing_key": "product key",
    "rollouts": 1,
    "live_rollouts": 1,
    "deploy_token_id": null,
    "encrypted": false,
    "sha256": "9b74c9897bac770ffc029102a200c5de11a3f7c45be0c6a8d9e1f2031425364a",
    "signature_checked": true
  }
}
```

</details>

| Status | When |
|---|---|
| 200 | The same image was there already: `already_uploaded` is true |
| 413 | Larger than the server's limit |
| 422 | Not signed with a registered key |
| 507 | The project's image quota is full |

### Get a release and its rollouts

`GET /api/v1/releases/{id}`

**Needs:** Viewer, or a deploy token. An API token needs `updates:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/releases/<id>?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "release": {
    "id": 7,
    "hardware": "nrf52840dk/nrf52840",
    "version": "1.4.0",
    "size": 284512,
    "signature": "ECDSA",
    "note": "Fixes the cold start",
    "uploaded_at": "2026-12-17T01:30:00Z",
    "uploaded_by": "ana",
    "signing_key_id": 1,
    "signing_key": "product key",
    "rollouts": 1,
    "live_rollouts": 1,
    "deploy_token_id": null,
    "encrypted": false,
    "sha256": "9b74c9897bac770ffc029102a200c5de11a3f7c45be0c6a8d9e1f2031425364a",
    "signature_checked": true
  },
  "rollouts": [
    {
      "id": 5,
      "release_id": 7,
      "cohort": "beta",
      "percent": 10,
      "created_at": "2026-12-17T01:30:00Z",
      "created_by": "ana",
      "updated_at": "2026-12-17T01:30:00Z",
      "ended_at": null,
      "version": "1.4.0",
      "hardware": "nrf52840dk/nrf52840",
      "size": 284512,
      "offered": 2,
      "installed": 8,
      "failed": 0,
      "state": "running",
      "pause_after_failures": 5,
      "failure_paused_at": null,
      "restore_paused_at": null
    }
  ]
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

### Delete a release

`DELETE /api/v1/releases/{id}`

A deploy token deletes only what it uploaded.

**Needs:** Operator, or a deploy token. An API token needs `updates:write`.

```bash
curl -X DELETE -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/releases/<id>?project=acme-pumps"
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Not found |
| 409 | A rollout of it is running or paused |

### List rollouts

`GET /api/v1/rollouts`

Newest first, with those that ended after all others. There's no `next` on the last page.

**Needs:** Viewer, or a deploy token. An API token needs `updates:read`.

| Parameter | Meaning |
|---|---|
| `limit` | 1 to 500. 200 by default |
| `before` | The `next` of the answer before, for the page after it |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/rollouts?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "rollouts": [
    {
      "id": 5,
      "release_id": 7,
      "cohort": "beta",
      "percent": 10,
      "created_at": "2026-12-17T01:30:00Z",
      "created_by": "ana",
      "updated_at": "2026-12-17T01:30:00Z",
      "ended_at": null,
      "version": "1.4.0",
      "hardware": "nrf52840dk/nrf52840",
      "size": 284512,
      "offered": 2,
      "installed": 8,
      "failed": 0,
      "state": "running",
      "pause_after_failures": 5,
      "failure_paused_at": null,
      "restore_paused_at": null
    }
  ],
  "next": "live.5"
}
```

</details>

### Start a rollout

`POST /api/v1/rollouts`

An empty `cohort` means every device. Send `replace` as true unless you want the earlier rollouts to go on. `pause_after_failures` pauses it once that many devices have failed its update; it defaults to 0, which never does.

**Needs:** Operator, or a deploy token. An API token needs `updates:write`.

**Send:** `release_id`, `percent`, and if you like `cohort`, `replace`, `pause_after_failures`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/rollouts?project=acme-pumps" \
  -d '{"release_id": 7, "cohort": "beta", "percent": 10, "pause_after_failures": 5, "replace": true}'
```

<details>
<summary>What each field means</summary>

| Field | Meaning |
|---|---|
| `replace` | Ends the earlier rollouts of the same hardware to the same cohort, once this one has started. Without it they go on beside it, and are listed as overtaken when this one is at 100%. |
| `pause_after_failures` | Pause the rollout once this many devices have failed its update for good: the bootloader refused the image, or it failed three times. Resuming it allows as many more. 0, the default, never pauses it. |

</details>

<details>
<summary>The answer, 201</summary>

```json
{
  "rollout": {
    "id": 5,
    "release_id": 7,
    "cohort": "beta",
    "percent": 10,
    "created_at": "2026-12-17T01:30:00Z",
    "created_by": "ana",
    "updated_at": "2026-12-17T01:30:00Z",
    "ended_at": null,
    "version": "1.4.0",
    "hardware": "nrf52840dk/nrf52840",
    "size": 284512,
    "offered": 2,
    "installed": 8,
    "failed": 0,
    "state": "running",
    "pause_after_failures": 5,
    "failure_paused_at": null,
    "restore_paused_at": null
  },
  "devices_reached": 10,
  "devices_matching": 96
}
```

</details>

| Status | When |
|---|---|
| 404 | No such release |
| 409 | The release isn't signed with a registered key |

### Get a rollout and its devices

`GET /api/v1/rollouts/{id}`

The devices that failed come first, then those that changed last. When there are more, the answer has `next_offset`: ask again with `offset` set to it, until an answer has none.

**Needs:** Viewer, or a deploy token. An API token needs `updates:read`.

| Parameter | Meaning |
|---|---|
| `state` | Only the devices in this state |
| `limit` | How many devices to return, from 1 to 1,000 |
| `offset` | How many devices to pass over: an earlier answer's `next_offset` |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/rollouts/<id>?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "rollout": {
    "id": 5,
    "release_id": 7,
    "cohort": "beta",
    "percent": 10,
    "created_at": "2026-12-17T01:30:00Z",
    "created_by": "ana",
    "updated_at": "2026-12-17T01:30:00Z",
    "ended_at": null,
    "version": "1.4.0",
    "hardware": "nrf52840dk/nrf52840",
    "size": 284512,
    "offered": 2,
    "installed": 8,
    "failed": 0,
    "state": "running",
    "pause_after_failures": 5,
    "failure_paused_at": null,
    "restore_paused_at": null
  },
  "devices_reached": 10,
  "devices_matching": 96,
  "devices": [
    {
      "rollout_id": 5,
      "device_id": "dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718",
      "device_name": "pump 1",
      "version": "1.4.0",
      "offers": 1,
      "failures": 0,
      "last_outcome": 1,
      "downloaded": 284512,
      "size": 284512,
      "offered_at": "2026-12-17T01:30:00Z",
      "updated_at": "2026-12-17T01:30:00Z",
      "state": "installed",
      "last_outcome_name": "Installed"
    }
  ]
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

### Get a device's progress in a rollout

`GET /api/v1/rollouts/{id}/devices/{device}`

One row of the rollout's `devices`: where this device is in it. 404 if the rollout hasn't reached the device. Not for deploy tokens, which read every device's progress in the rollout itself.

**Needs:** Viewer. An API token needs `updates:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/rollouts/<id>/devices/<id>?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "rollout_id": 5,
  "device_id": "dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718",
  "device_name": "pump 1",
  "version": "1.4.0",
  "offers": 1,
  "failures": 0,
  "last_outcome": 1,
  "downloaded": 284512,
  "size": 284512,
  "offered_at": "2026-12-17T01:30:00Z",
  "updated_at": "2026-12-17T01:30:00Z",
  "state": "installed",
  "last_outcome_name": "Installed"
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

### Change a rollout's percentage

`POST /api/v1/rollouts/{id}/percent`

**Needs:** Operator, or a deploy token. An API token needs `updates:write`.

**Send:** `percent`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/rollouts/<id>/percent?project=acme-pumps" \
  -d '{"percent": 50}'
```

<details>
<summary>The answer, 200</summary>

```json
{
  "rollout": {
    "id": 5,
    "release_id": 7,
    "cohort": "beta",
    "percent": 10,
    "created_at": "2026-12-17T01:30:00Z",
    "created_by": "ana",
    "updated_at": "2026-12-17T01:30:00Z",
    "ended_at": null,
    "version": "1.4.0",
    "hardware": "nrf52840dk/nrf52840",
    "size": 284512,
    "offered": 2,
    "installed": 8,
    "failed": 0,
    "state": "running",
    "pause_after_failures": 5,
    "failure_paused_at": null,
    "restore_paused_at": null
  },
  "devices_reached": 10,
  "devices_matching": 96
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |
| 409 | It has ended |

### Pause a rollout

`POST /api/v1/rollouts/{id}/pause`

**Needs:** Operator, or a deploy token. An API token needs `updates:write`.

```bash
curl -X POST -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/rollouts/<id>/pause?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "rollout": {
    "id": 5,
    "release_id": 7,
    "cohort": "beta",
    "percent": 10,
    "created_at": "2026-12-17T01:30:00Z",
    "created_by": "ana",
    "updated_at": "2026-12-17T01:30:00Z",
    "ended_at": null,
    "version": "1.4.0",
    "hardware": "nrf52840dk/nrf52840",
    "size": 284512,
    "offered": 2,
    "installed": 8,
    "failed": 0,
    "state": "paused",
    "pause_after_failures": 5,
    "failure_paused_at": null,
    "restore_paused_at": null
  },
  "devices_reached": 10,
  "devices_matching": 96
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |
| 409 | Its state doesn't allow it |

### Resume a rollout

`POST /api/v1/rollouts/{id}/resume`

**Needs:** Operator, or a deploy token. An API token needs `updates:write`.

```bash
curl -X POST -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/rollouts/<id>/resume?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "rollout": {
    "id": 5,
    "release_id": 7,
    "cohort": "beta",
    "percent": 10,
    "created_at": "2026-12-17T01:30:00Z",
    "created_by": "ana",
    "updated_at": "2026-12-17T01:30:00Z",
    "ended_at": null,
    "version": "1.4.0",
    "hardware": "nrf52840dk/nrf52840",
    "size": 284512,
    "offered": 2,
    "installed": 8,
    "failed": 0,
    "state": "running",
    "pause_after_failures": 5,
    "failure_paused_at": null,
    "restore_paused_at": null
  },
  "devices_reached": 10,
  "devices_matching": 96
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |
| 409 | Its state doesn't allow it |

### End a rollout

`POST /api/v1/rollouts/{id}/abort`

An ended rollout never starts again.

**Needs:** Operator, or a deploy token. An API token needs `updates:write`.

```bash
curl -X POST -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/rollouts/<id>/abort?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "rollout": {
    "id": 5,
    "release_id": 7,
    "cohort": "beta",
    "percent": 10,
    "created_at": "2026-12-17T01:30:00Z",
    "created_by": "ana",
    "updated_at": "2026-12-17T01:30:00Z",
    "ended_at": "2026-12-17T01:30:00Z",
    "version": "1.4.0",
    "hardware": "nrf52840dk/nrf52840",
    "size": 284512,
    "offered": 2,
    "installed": 8,
    "failed": 0,
    "state": "ended",
    "pause_after_failures": 5,
    "failure_paused_at": null,
    "restore_paused_at": null
  },
  "devices_reached": 10,
  "devices_matching": 96
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |
| 409 | Its state doesn't allow it |

## Signing keys
<!-- icon: lucide/signature -->
<!-- summary: Which signed images the server accepts. -->

| Call | What it does |
|---|---|
| `GET /api/v1/signing-keys` | [List signing keys](#list-signing-keys) |
| `POST /api/v1/signing-keys` | [Register a signing key](#register-a-signing-key) |
| `DELETE /api/v1/signing-keys/{id}` | [Delete a signing key](#delete-a-signing-key) |

### List signing keys

`GET /api/v1/signing-keys`

**Needs:** Viewer. An API token needs `settings:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/signing-keys?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "signing_keys": [
    {
      "id": 1,
      "name": "product key",
      "kind": "ECDSA P-256",
      "key_id": "9b74c9897bac770ffc029102a200c5de11a3f7c45be0c6a8d9e1f2031425364a",
      "created_at": "2026-12-17T01:30:00Z",
      "created_by": "root",
      "releases": 3
    }
  ]
}
```

</details>

### Register a signing key

`POST /api/v1/signing-keys`

Only the public half. Once a project has a key, it accepts only images signed with one.

**Needs:** Administrator. An API token needs `settings:write`.

**Send:** `name`, `public_key`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/signing-keys?project=acme-pumps" \
  -d '{"name": "product key", "public_key": "-----BEGIN PUBLIC KEY-----\n…\n-----END PUBLIC KEY-----\n"}'
```

<details>
<summary>The answer, 201</summary>

```json
{
  "signing_key": {
    "id": 1,
    "name": "product key",
    "kind": "ECDSA P-256",
    "key_id": "9b74c9897bac770ffc029102a200c5de11a3f7c45be0c6a8d9e1f2031425364a",
    "created_at": "2026-12-17T01:30:00Z",
    "created_by": "root",
    "releases": 3
  },
  "releases_checked": 3
}
```

</details>

| Status | When |
|---|---|
| 409 | The key is registered already |

### Delete a signing key

`DELETE /api/v1/signing-keys/{id}`

**Needs:** Administrator. An API token needs `settings:write`.

```bash
curl -X DELETE -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/signing-keys/<id>?project=acme-pumps"
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Not found |

## Deploy tokens
<!-- icon: lucide/git-branch -->
<!-- summary: Tokens for build machines. -->

| Call | What it does |
|---|---|
| `GET /api/v1/deploy-tokens` | [List deploy tokens](#list-deploy-tokens) |
| `POST /api/v1/deploy-tokens` | [Make a deploy token](#make-a-deploy-token) |
| `POST /api/v1/deploy-tokens/{id}/revoke` | [Revoke a deploy token](#revoke-a-deploy-token) |

### List deploy tokens

`GET /api/v1/deploy-tokens`

**Needs:** Administrator. An API token needs `settings:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/deploy-tokens?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "deploy_tokens": [
    {
      "id": 2,
      "name": "CI",
      "cohorts": [
        "test-bench"
      ],
      "expires_at": "2027-12-17T01:30:00Z",
      "created_at": "2026-12-17T01:30:00Z",
      "created_by": "root",
      "last_used_at": null,
      "revoked_at": null,
      "releases": 0
    }
  ]
}
```

</details>

### Make a deploy token

`POST /api/v1/deploy-tokens`

Each cohort must be one a device in the project has, spelled exactly: otherwise the answer is 400, with `cohorts` listing the cohorts there are. `days` is 30, 90, 180 or 365. The token is given only this once.

**Needs:** Administrator. An API token needs `settings:write`.

**Send:** `name`, `cohorts`, `days`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/deploy-tokens?project=acme-pumps" \
  -d '{"name": "CI", "cohorts": ["test-bench"], "days": 365}'
```

<details>
<summary>The answer, 201</summary>

```json
{
  "deploy_token": {
    "id": 2,
    "name": "CI",
    "cohorts": [
      "test-bench"
    ],
    "expires_at": "2027-12-17T01:30:00Z",
    "created_at": "2026-12-17T01:30:00Z",
    "created_by": "root",
    "last_used_at": null,
    "revoked_at": null,
    "releases": 0
  },
  "token": "tgd_…"
}
```

</details>

### Revoke a deploy token

`POST /api/v1/deploy-tokens/{id}/revoke`

**Needs:** Administrator. An API token needs `settings:write`.

```bash
curl -X POST -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/deploy-tokens/<id>/revoke?project=acme-pumps"
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Not found |

## Crashes
<!-- icon: lucide/bug -->
<!-- summary: Issues, crashes, coredumps and symbol files. -->

| Call | What it does |
|---|---|
| `GET /api/v1/issues` | [List issues](#list-issues) |
| `GET /api/v1/issues/{id}` | [Get an issue and its crashes](#get-an-issue-and-its-crashes) |
| `POST /api/v1/issues/{id}/archive` | [Archive an issue](#archive-an-issue) |
| `POST /api/v1/issues/{id}/unarchive` | [Bring back an archived issue](#bring-back-an-archived-issue) |
| `GET /api/v1/crashes` | [List crashes](#list-crashes) |
| `GET /api/v1/crashes/{id}` | [Get a crash](#get-a-crash) |
| `GET /api/v1/crashes/{id}/coredump` | [Download a coredump](#download-a-coredump) |
| `GET /api/v1/symbols` | [List symbol files](#list-symbol-files) |
| `POST /api/v1/symbols` | [Upload a symbol file](#upload-a-symbol-file) |
| `POST /api/v1/symbols/delete-unused` | [Delete unused symbol files](#delete-unused-symbol-files) |
| `DELETE /api/v1/symbols/{build}` | [Delete a symbol file](#delete-a-symbol-file) |

### List issues

`GET /api/v1/issues`

The last seen first. An issue groups crashes with the same cause. There's no `next` on the last page.

**Needs:** Viewer. An API token needs `crashes:read`.

| Parameter | Meaning |
|---|---|
| `archived` | true lists the archived issues instead of the open ones. |
| `q` | Text in the title, ignoring case |
| `limit` | 1 to 500. 200 by default |
| `before` | The `next` of the answer before, for the page after it |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/issues?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "issues": [
    {
      "id": 9,
      "title": "Bus fault in pump_start",
      "reason": 25,
      "target": 3,
      "first_seen_at": "2026-12-17T01:30:00Z",
      "last_seen_at": "2026-12-17T01:30:00Z",
      "crash_count": 14,
      "device_count": 3
    }
  ],
  "next": "1797471000000000.9"
}
```

</details>

### Get an issue and its crashes

`GET /api/v1/issues/{id}`

Its crashes come newest first. There's no `next` on the last page of them.

**Needs:** Viewer. An API token needs `crashes:read`.

| Parameter | Meaning |
|---|---|
| `limit` | 1 to 500. 200 by default |
| `before` | The `next` of the answer before, for the page after it |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/issues/<id>?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "issue": {
    "id": 9,
    "title": "Bus fault in pump_start",
    "reason": 25,
    "target": 3,
    "first_seen_at": "2026-12-17T01:30:00Z",
    "last_seen_at": "2026-12-17T01:30:00Z",
    "crash_count": 14,
    "device_count": 3
  },
  "crashes": [
    {
      "id": 31,
      "device_id": "dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718",
      "device_name": "pump 1",
      "message_id": 4712,
      "received_at": "2026-12-17T01:30:00Z",
      "build_id": "5f0c9d1e2a3b4c5d6e7f8091a2b3c4d5e6f70819",
      "flags": 0,
      "size": 4096,
      "status": "waiting for symbols",
      "attempts": 0,
      "reason": 25,
      "target": 3,
      "error": null,
      "issue_id": null,
      "decoded_at": null
    }
  ],
  "next": "1797471000000000.31"
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

### Archive an issue

`POST /api/v1/issues/{id}/archive`

The issue leaves the open issues. It comes back by itself if a device crashes that way again, with reopened_at set. Archiving an archived issue changes nothing.

**Needs:** Operator. An API token needs `crashes:write`.

```bash
curl -X POST -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/issues/<id>/archive?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "id": 9,
  "title": "Bus fault in pump_start",
  "reason": 25,
  "target": 3,
  "first_seen_at": "2026-12-17T01:30:00Z",
  "last_seen_at": "2026-12-17T01:30:00Z",
  "crash_count": 14,
  "device_count": 3,
  "unread": false,
  "archived_at": "2026-12-19T09:00:00Z",
  "archived_by": "ana"
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

### Bring back an archived issue

`POST /api/v1/issues/{id}/unarchive`

The issue is open again. Bringing back an open issue changes nothing.

**Needs:** Operator. An API token needs `crashes:write`.

```bash
curl -X POST -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/issues/<id>/unarchive?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "id": 9,
  "title": "Bus fault in pump_start",
  "reason": 25,
  "target": 3,
  "first_seen_at": "2026-12-17T01:30:00Z",
  "last_seen_at": "2026-12-17T01:30:00Z",
  "crash_count": 14,
  "device_count": 3,
  "unread": false
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

### List crashes

`GET /api/v1/crashes`

Newest first. `status` is `decoding`, `decoded`, `waiting for symbols` or `not decoded`. There's no `next` on the last page.

**Needs:** Viewer. An API token needs `crashes:read`.

| Parameter | Meaning |
|---|---|
| `undecoded` | `true` for only those not decoded |
| `limit` | 1 to 500. 200 by default |
| `before` | The `next` of the answer before, for the page after it |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/crashes?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "crashes": [
    {
      "id": 31,
      "device_id": "dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718",
      "device_name": "pump 1",
      "message_id": 4712,
      "received_at": "2026-12-17T01:30:00Z",
      "build_id": "5f0c9d1e2a3b4c5d6e7f8091a2b3c4d5e6f70819",
      "flags": 0,
      "size": 4096,
      "status": "waiting for symbols",
      "attempts": 0,
      "reason": 25,
      "target": 3,
      "error": null,
      "issue_id": null,
      "decoded_at": null
    }
  ],
  "next": "1797471000000000.31"
}
```

</details>

### Get a crash

`GET /api/v1/crashes/{id}`

A decoded crash also has `result`, with its threads and stacks.

**Needs:** Viewer. An API token needs `crashes:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/crashes/<id>?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "id": 31,
  "device_id": "dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718",
  "device_name": "pump 1",
  "message_id": 4712,
  "received_at": "2026-12-17T01:30:00Z",
  "build_id": "5f0c9d1e2a3b4c5d6e7f8091a2b3c4d5e6f70819",
  "flags": 0,
  "size": 4096,
  "status": "waiting for symbols",
  "attempts": 0,
  "reason": 25,
  "target": 3,
  "error": null,
  "issue_id": null,
  "decoded_at": null
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

### Download a coredump

`GET /api/v1/crashes/{id}/coredump`

It can hold secrets from the device's memory, so each download is in the audit log.

**Needs:** Operator. An API token needs `crashes:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/crashes/<id>/coredump?project=acme-pumps"
```

The answer is 200, with the file.

| Status | When |
|---|---|
| 404 | Not found |

### List symbol files

`GET /api/v1/symbols`

Newest first. There's no `next` on the last page.

**Needs:** Viewer. An API token needs `crashes:read`.

| Parameter | Meaning |
|---|---|
| `limit` | 1 to 500. 200 by default |
| `before` | The `next` of the answer before, for the page after it |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/symbols?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "symbol_files": [
    {
      "build_id": "5f0c9d1e2a3b4c5d6e7f8091a2b3c4d5e6f70819",
      "name": "zephyr.elf",
      "size": 3145728,
      "machine": "EM_ARM",
      "uploaded_at": "2026-12-17T01:30:00Z",
      "devices": 128
    }
  ],
  "next": "1797471000000000.5f0c9d1e2a3b4c5d6e7f8091a2b3c4d5e6f70819"
}
```

</details>

### Upload a symbol file

`POST /api/v1/symbols`

**Needs:** Operator, or a deploy token. An API token needs `crashes:write`.

| Parameter | Meaning |
|---|---|
| `name` | What to call it |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/symbols?name=…&project=acme-pumps" \
  --data-binary @zephyr.elf
```

<details>
<summary>The answer, 201</summary>

```json
{
  "symbol_file": {
    "build_id": "5f0c9d1e2a3b4c5d6e7f8091a2b3c4d5e6f70819",
    "name": "zephyr.elf",
    "size": 3145728,
    "machine": "EM_ARM",
    "uploaded_at": "2026-12-17T01:30:00Z",
    "devices": 128
  },
  "crashes_requeued": 2
}
```

</details>

| Status | When |
|---|---|
| 200 | It was there already: `already_uploaded` is true |
| 409 | Another file has this build ID |
| 413 | Larger than the server's limit |

### Delete unused symbol files

`POST /api/v1/symbols/delete-unused`

Those of builds that no device ran at its last check-in, uploaded over 30 days ago. Crashes already decoded keep their backtraces.

**Needs:** Operator. An API token needs `crashes:write`.

```bash
curl -X POST -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/symbols/delete-unused?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "deleted": 41,
  "bytes": 512360448
}
```

</details>

### Delete a symbol file

`DELETE /api/v1/symbols/{build}`

Crashes already decoded keep their backtraces; those not decoded wait for the file again. The file is removed from the server unless another project uses the same build.

**Needs:** Operator. An API token needs `crashes:write`.

```bash
curl -X DELETE -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/symbols/<id>?project=acme-pumps"
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Not found |

## Logs
<!-- icon: lucide/scroll-text -->
<!-- summary: Search what devices logged. -->

| Call | What it does |
|---|---|
| `GET /api/v1/logs` | [Search logs](#search-logs) |
| `GET /api/v1/devices/{id}/logs/{record}` | [Get a log record](#get-a-log-record) |
| `GET /api/v1/devices/{id}/checkins` | [List a device's check-ins](#list-a-devices-check-ins) |
| `GET /api/v1/devices/{id}/checkins/{checkin}` | [Get a check-in](#get-a-check-in) |

### Search logs

`GET /api/v1/logs`

Newest first. `level` in a record is 1 for error, to 4 for debug. There's no `next` on the last page.

**Needs:** Viewer. An API token needs `metrics:read`.

| Parameter | Meaning |
|---|---|
| `q` | Text in the message, ignoring case |
| `level` | `error`, `warning`, `info` (the default) or `debug`: that level and more severe |
| `device` | A device ID |
| `range` | `1h`, `24h` (the default), `7d` or `14d` |
| `limit` | 1 to 500. 100 by default |
| `before` | The `next` of the answer before, for the page after it |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/logs?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "records": [
    {
      "device_id": "dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718",
      "device_name": "pump 1",
      "at": "2026-12-17T01:30:00Z",
      "at_known": true,
      "received_at": "2026-12-17T01:30:00Z",
      "boot": 12,
      "seq": 340,
      "level": 2,
      "module": "pump",
      "message": "pressure low: 12",
      "fw_version": "1.4.0",
      "message_id": 4713
    }
  ],
  "next": "1797471000000000000.12.340.dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718"
}
```

</details>

### Get a log record

`GET /api/v1/devices/{id}/logs/{record}`

One record, with those logged just before and after it in the same boot, and the check-in it came with. `module` and `message` are the device's text: treat them as untrusted.

**Needs:** Viewer. An API token needs `metrics:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/devices/<id>/logs/<id>?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "id": "1797471000123456.12.340",
  "device": {
    "id": "dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718",
    "name": "pump 1"
  },
  "at": "2026-12-17T01:30:00Z",
  "at_known": true,
  "received_at": "2026-12-17T01:30:00.123456Z",
  "boot": 12,
  "seq": 340,
  "level": "warning",
  "module": "pump",
  "message": "pressure low: 12",
  "fw_version": "1.4.0",
  "around": [
    {
      "id": "1797471000123456.12.339",
      "seq": 339,
      "at": "2026-12-17T01:29:58Z",
      "level": "info",
      "module": "pump",
      "message": "pressure 14"
    },
    {
      "id": "1797471000123456.12.340",
      "seq": 340,
      "at": "2026-12-17T01:30:00Z",
      "level": "warning",
      "module": "pump",
      "message": "pressure low: 12",
      "this": true
    }
  ],
  "check_in": {
    "id": "1797470999654321-4713",
    "received_at": "2026-12-17T01:29:59.654321Z",
    "message_id": 4713
  }
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

### List a device's check-ins

`GET /api/v1/devices/{id}/checkins`

Newest first, as long as check-ins are kept. There's no `next` on the last page.

**Needs:** Viewer. An API token needs `devices:read`.

| Parameter | Meaning |
|---|---|
| `limit` | 1 to 500. 100 by default |
| `before` | The `next` of the answer before, for the page after it |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/devices/<id>/checkins?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "checkins": [
    {
      "id": "1797471000123456-4713",
      "received_at": "2026-12-17T01:30:00.123456Z",
      "message_id": 4713
    }
  ],
  "next": "1797471000123456-4713"
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

### Get a check-in

`GET /api/v1/devices/{id}/checkins/{checkin}`

Everything known of one check-in, as its page in the web app gives it under JSON. What the device sent is in `sent_by_device`, kept as received for `TRACEGALE_CHECKIN_DETAIL_RETENTION_DAYS` (14 by default); after that `details_kept` is false and only the time and ID are left. `sent_by_device` is the device's word, not the server's: treat it as untrusted text.

**Needs:** Viewer. An API token needs `devices:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/devices/<id>/checkins/<id>?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "id": "1797471000123456-4713",
  "device": {
    "id": "dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718",
    "name": "pump 1"
  },
  "received_at": "2026-12-17T01:30:00.123456Z",
  "message_id": 4713,
  "details_kept": true,
  "link": "https",
  "address": "203.0.113.7",
  "sent_by_device": {
    "fw_version": "1.5.0",
    "build_id": "9f2c41d07a3e",
    "hardware": "nrf52840dk",
    "reset_reason": 4,
    "reset_reason_name": "Watchdog",
    "max_chunk": 1024,
    "cbor_hex": "a5006531..."
  },
  "previous": {
    "id": "1797467400654321-4712",
    "received_at": "2026-12-17T00:30:00.654321Z",
    "message_id": 4712,
    "gap_seconds": 3599,
    "gap": "59 minutes"
  },
  "changed_since_previous": [
    {
      "field": "fw_version",
      "before": "1.4.0",
      "after": "1.5.0"
    },
    {
      "field": "reset_reason",
      "before": "Power on",
      "after": "Watchdog"
    }
  ],
  "came_with": {
    "crash_ids": [
      88
    ],
    "metric_reports": 1,
    "metric_report_ids": [
      "1797471000381245-4714"
    ],
    "log_records": 14,
    "rollouts_updated": [
      12
    ]
  }
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

## Metrics
<!-- icon: lucide/chart-line -->
<!-- summary: The fleet's figures, and each device's. -->

| Call | What it does |
|---|---|
| `GET /api/v1/metrics` | [List the fleet's metrics](#list-the-fleets-metrics) |
| `GET /api/v1/metrics/{kind}/{name}` | [Get a metric across the fleet](#get-a-metric-across-the-fleet) |
| `GET /api/v1/devices/{id}/metrics` | [List a device's metrics](#list-a-devices-metrics) |
| `GET /api/v1/devices/{id}/metrics/{kind}/{name}` | [Get a device's metric](#get-a-devices-metric) |
| `GET /api/v1/devices/{id}/reports/{report}` | [Get a metric report](#get-a-metric-report) |

### List the fleet's metrics

`GET /api/v1/metrics`

**Needs:** Viewer. An API token needs `metrics:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/metrics?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "metrics": [
    {
      "name": "battery_mv",
      "kind": "gauge"
    }
  ]
}
```

</details>

### Get a metric across the fleet

`GET /api/v1/metrics/{kind}/{name}`

One row for each hour and firmware version.

**Needs:** Viewer. An API token needs `metrics:read`.

| Parameter | Meaning |
|---|---|
| `range` | `24h` (the default), `7d`, `30d`, `90d` or `1y` |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/metrics/gauge/battery_mv?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "name": "battery_mv",
  "kind": "gauge",
  "range": "24h",
  "hours": [
    {
      "hour": "2026-12-17T01:30:00Z",
      "fw_version": "1.4.0",
      "n": 250,
      "sum": 912500.0,
      "min": 3300,
      "max": 4100
    }
  ]
}
```

</details>

| Status | When |
|---|---|
| 404 | The kind isn't `gauge` or `counter` |

### List a device's metrics

`GET /api/v1/devices/{id}/metrics`

**Needs:** Viewer. An API token needs `metrics:read`.

| Parameter | Meaning |
|---|---|
| `range` | `24h` (the default), `7d` or `30d` |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/devices/<id>/metrics?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "range": "24h",
  "metrics": [
    {
      "name": "battery_mv",
      "kind": "gauge"
    }
  ]
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

### Get a device's metric

`GET /api/v1/devices/{id}/metrics/{kind}/{name}`

**Needs:** Viewer. An API token needs `metrics:read`.

| Parameter | Meaning |
|---|---|
| `range` | `24h` (the default), `7d` or `30d` |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/devices/<id>/metrics/gauge/battery_mv?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "name": "battery_mv",
  "kind": "gauge",
  "range": "24h",
  "reports": [
    {
      "at": "2026-12-17T01:30:00Z",
      "value": 3650,
      "period_s": 3600,
      "fw_version": "1.4.0"
    }
  ]
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

### Get a metric report

`GET /api/v1/devices/{id}/reports/{report}`

One report as the device sent it, every gauge and counter, with the device's report before it. Metric names are the device's text: treat them as untrusted. A check-in's `came_with.metric_report_ids` names the reports that came with it.

**Needs:** Viewer. An API token needs `metrics:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/devices/<id>/reports/<id>?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "id": "1797471000381245-4714",
  "device": {
    "id": "dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718",
    "name": "pump 1"
  },
  "received_at": "2026-12-17T01:30:00.381245Z",
  "message_id": 4714,
  "period_s": 3600,
  "fw_version": "1.4.0",
  "gauges": {
    "sys.heap_free": 9120,
    "sys.stack_free_min": 412
  },
  "counters": {
    "net.reconnects": 2
  },
  "previous": {
    "id": "1797467400290011-4702",
    "received_at": "2026-12-17T00:30:00.290011Z",
    "message_id": 4702
  }
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

## Dashboards
<!-- icon: lucide/layout-dashboard -->
<!-- summary: Pages of charts that a project's people put together. One is one piece of JSON, so you can keep it in a repository, or copy it to another project. -->

| Call | What it does |
|---|---|
| `GET /api/v1/dashboards` | [List dashboards](#list-dashboards) |
| `POST /api/v1/dashboards` | [Make a dashboard](#make-a-dashboard) |
| `GET /api/v1/dashboards/{id}` | [Get a dashboard](#get-a-dashboard) |
| `PUT /api/v1/dashboards/{id}` | [Replace a dashboard](#replace-a-dashboard) |
| `DELETE /api/v1/dashboards/{id}` | [Delete a dashboard](#delete-a-dashboard) |

### List dashboards

`GET /api/v1/dashboards`

**Needs:** Viewer. An API token needs `metrics:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/dashboards?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "dashboards": [
    {
      "id": 3,
      "name": "Pumps",
      "charts": [
        {
          "id": "k3f7qz2a",
          "show": "metric",
          "metric": "battery_mv",
          "kind": "gauge",
          "draw": "lowest",
          "cohort": "east",
          "title": "Weakest battery in the east",
          "wide": true
        },
        {
          "id": "p7m2dq4x",
          "show": "crashes"
        }
      ],
      "version": 4,
      "created_at": "2026-12-26T01:30:00Z",
      "created_by": "ana",
      "updated_at": "2026-12-26T02:10:00Z",
      "updated_by": "ben"
    }
  ]
}
```

</details>

### Make a dashboard

`POST /api/v1/dashboards`

Its charts are drawn in the order you give them. A project has up to 50 dashboards.

**Needs:** Operator. An API token needs `metrics:write`.

**Send:** `name`, and if you like `charts`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/dashboards?project=acme-pumps" \
  -d '{"name": "Pumps", "charts": [{"show": "metric", "metric": "battery_mv", "kind": "gauge", "draw": "lowest", "cohort": "east", "title": "Weakest battery in the east", "wide": true}, {"show": "crashes"}]}'
```

<details>
<summary>What each field means</summary>

| Field | Meaning |
|---|---|
| `charts[].id` | Tells it from the others on its dashboard. The server gives it one. |
| `charts[].show` | `devices` is a list of the ten devices with the lowest or highest last value of a metric. One of `metric`, `devices`, `online`, `crashes`, `updates`, `versions`, `logs`. |
| `charts[].metric` | For `metric` and `devices`: its name, as devices report it. The firmware's own start with `sys.` |
| `charts[].kind` | `gauge` if you leave it out. One of `gauge`, `counter`. |
| `charts[].draw` | For a gauge `average` (with the lowest and highest), `lowest`, `highest`, `versions` or `cohorts`; for a counter `total`, `versions` or `cohorts`; for `devices` `lowest` or `highest`; for `online` `total` or `versions`. The first of each if you leave it out. |
| `charts[].cohort` | Only this cohort's devices. An empty one is the devices without a cohort. |
| `charts[].devices` | Only these devices, by ID, with a line for each. Not for `online` and `devices`, nor together with `cohort`. |
| `charts[].wide` | Across the page rather than half of it. |

</details>

<details>
<summary>The answer, 201</summary>

```json
{
  "id": 3,
  "name": "Pumps",
  "charts": [
    {
      "id": "k3f7qz2a",
      "show": "metric",
      "metric": "battery_mv",
      "kind": "gauge",
      "draw": "lowest",
      "cohort": "east",
      "title": "Weakest battery in the east",
      "wide": true
    },
    {
      "id": "p7m2dq4x",
      "show": "crashes"
    }
  ],
  "version": 4,
  "created_at": "2026-12-26T01:30:00Z",
  "created_by": "ana",
  "updated_at": "2026-12-26T02:10:00Z",
  "updated_by": "ben"
}
```

</details>

| Status | When |
|---|---|
| 409 | Another dashboard has that name, or there are 50 |

### Get a dashboard

`GET /api/v1/dashboards/{id}`

**Needs:** Viewer. An API token needs `metrics:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/dashboards/<id>?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "id": 3,
  "name": "Pumps",
  "charts": [
    {
      "id": "k3f7qz2a",
      "show": "metric",
      "metric": "battery_mv",
      "kind": "gauge",
      "draw": "lowest",
      "cohort": "east",
      "title": "Weakest battery in the east",
      "wide": true
    },
    {
      "id": "p7m2dq4x",
      "show": "crashes"
    }
  ],
  "version": 4,
  "created_at": "2026-12-26T01:30:00Z",
  "created_by": "ana",
  "updated_at": "2026-12-26T02:10:00Z",
  "updated_by": "ben"
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

### Replace a dashboard

`PUT /api/v1/dashboards/{id}`

Takes what `GET` gave you, with your changes, or a dashboard from another project. A chart that keeps its `id` stays the same chart.

**Needs:** Operator. An API token needs `metrics:write`.

**Send:** `name`, and if you like `charts`, `version`.

```bash
curl -X PUT -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/dashboards/<id>?project=acme-pumps" \
  -d '{"name": "Pumps", "charts": [{"show": "metric", "metric": "battery_mv", "kind": "gauge", "draw": "lowest", "cohort": "east", "title": "Weakest battery in the east", "wide": true}, {"show": "crashes"}], "version": 3}'
```

<details>
<summary>What each field means</summary>

| Field | Meaning |
|---|---|
| `charts[].id` | Tells it from the others on its dashboard. The server gives it one. |
| `charts[].show` | `devices` is a list of the ten devices with the lowest or highest last value of a metric. One of `metric`, `devices`, `online`, `crashes`, `updates`, `versions`, `logs`. |
| `charts[].metric` | For `metric` and `devices`: its name, as devices report it. The firmware's own start with `sys.` |
| `charts[].kind` | `gauge` if you leave it out. One of `gauge`, `counter`. |
| `charts[].draw` | For a gauge `average` (with the lowest and highest), `lowest`, `highest`, `versions` or `cohorts`; for a counter `total`, `versions` or `cohorts`; for `devices` `lowest` or `highest`; for `online` `total` or `versions`. The first of each if you leave it out. |
| `charts[].cohort` | Only this cohort's devices. An empty one is the devices without a cohort. |
| `charts[].devices` | Only these devices, by ID, with a line for each. Not for `online` and `devices`, nor together with `cohort`. |
| `charts[].wide` | Across the page rather than half of it. |
| `version` | The version that you changed. If there's a newer one, the answer is 409. Leave it out to replace whatever is there. |

</details>

<details>
<summary>The answer, 200</summary>

```json
{
  "id": 3,
  "name": "Pumps",
  "charts": [
    {
      "id": "k3f7qz2a",
      "show": "metric",
      "metric": "battery_mv",
      "kind": "gauge",
      "draw": "lowest",
      "cohort": "east",
      "title": "Weakest battery in the east",
      "wide": true
    },
    {
      "id": "p7m2dq4x",
      "show": "crashes"
    }
  ],
  "version": 4,
  "created_at": "2026-12-26T01:30:00Z",
  "created_by": "ana",
  "updated_at": "2026-12-26T02:10:00Z",
  "updated_by": "ben"
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |
| 409 | It has been changed since that version, or another dashboard has that name |

### Delete a dashboard

`DELETE /api/v1/dashboards/{id}`

**Needs:** Operator. An API token needs `metrics:write`.

```bash
curl -X DELETE -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/dashboards/<id>?project=acme-pumps"
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Not found |

## Alerts
<!-- icon: lucide/bell -->
<!-- summary: What people want to hear of by email, and what was found. The web app calls a rule an alert. -->

| Call | What it does |
|---|---|
| `GET /api/v1/alert-rules` | [List alert rules](#list-alert-rules) |
| `POST /api/v1/alert-rules` | [Make an alert rule](#make-an-alert-rule) |
| `GET /api/v1/alert-rules/{id}` | [Get an alert rule](#get-an-alert-rule) |
| `PUT /api/v1/alert-rules/{id}` | [Replace an alert rule](#replace-an-alert-rule) |
| `DELETE /api/v1/alert-rules/{id}` | [Delete an alert rule](#delete-an-alert-rule) |
| `GET /api/v1/alerts` | [List alerts](#list-alerts) |

### List alert rules

`GET /api/v1/alert-rules`

**Needs:** Viewer. An API token needs `metrics:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/alert-rules?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "alert_rules": [
    {
      "id": 4,
      "name": "Weak batteries in the east",
      "watch": "metric",
      "settings": {
        "metric": "battery_mv",
        "kind": "gauge",
        "below": 3300,
        "minutes": 60,
        "cohort": "east"
      },
      "emails": [
        "ana@example.com"
      ],
      "zone": "Asia/Manila",
      "enabled": true,
      "created_at": "2026-12-26T01:30:00Z",
      "created_by": "ana",
      "updated_at": "2026-12-26T02:10:00Z",
      "updated_by": "ben",
      "checked_at": "2026-12-26T05:59:12Z",
      "last_email_at": "2026-12-26T04:12:12Z",
      "open": 1
    }
  ]
}
```

</details>

### Make an alert rule

`POST /api/v1/alert-rules`

It's checked within a minute, and every minute after. A project has up to 100.

**Needs:** Operator. An API token needs `metrics:write`.

**Send:** `watch`, `settings`, and if you like `name`, `emails`, `zone`, `enabled`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/alert-rules?project=acme-pumps" \
  -d '{"name": "Weak batteries in the east", "watch": "metric", "settings": {"metric": "battery_mv", "kind": "gauge", "below": 3300, "minutes": 60, "cohort": "east"}, "emails": ["ana@example.com"], "zone": "Asia/Manila"}'
```

<details>
<summary>What each field means</summary>

| Field | Meaning |
|---|---|
| `name` | Named after what it watches if you leave it out. |
| `watch` | One of `silent`, `metric`, `crashes`, `updates`. |
| `settings.hours` | For `silent`: how long a device may go without a check-in. |
| `settings.metric` | For `metric`: its name on devices. |
| `settings.kind` | For `metric`, `gauge` by default. A counter counts what was added since the report before. One of `gauge`, `counter`. |
| `settings.below` | For `metric`: a value under this counts, in the unit that devices send. |
| `settings.above` | For `metric`: a value over this counts. Give `below`, `above` or both. |
| `settings.minutes` | For `metric`: how long it has to last before anyone hears of it. |
| `settings.new_issues` | For `crashes`: each new issue, and one that comes back after it was archived. |
| `settings.per_hour` | For `crashes`: more crashes than this in an hour. |
| `settings.failed` | For `updates`: each device that an update fails on. |
| `settings.paused` | For `updates`: a rollout that pauses itself. |
| `settings.cohort` | Only devices in this cohort, or with "" those in none. |
| `emails` | Who hears of it. Without any, it only shows in the web app and here. |
| `zone` | The time zone for the times in its emails, UTC by default. |
| `enabled` | Whether it's checked. `true` by default. |

</details>

<details>
<summary>The answer, 201</summary>

```json
{
  "id": 4,
  "name": "Weak batteries in the east",
  "watch": "metric",
  "settings": {
    "metric": "battery_mv",
    "kind": "gauge",
    "below": 3300,
    "minutes": 60,
    "cohort": "east"
  },
  "emails": [
    "ana@example.com"
  ],
  "zone": "Asia/Manila",
  "enabled": true,
  "created_at": "2026-12-26T01:30:00Z",
  "created_by": "ana",
  "updated_at": "2026-12-26T02:10:00Z",
  "updated_by": "ben",
  "checked_at": "2026-12-26T05:59:12Z",
  "last_email_at": "2026-12-26T04:12:12Z",
  "open": 1
}
```

</details>

| Status | When |
|---|---|
| 409 | There are 100 |

### Get an alert rule

`GET /api/v1/alert-rules/{id}`

**Needs:** Viewer. An API token needs `metrics:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/alert-rules/<id>?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "id": 4,
  "name": "Weak batteries in the east",
  "watch": "metric",
  "settings": {
    "metric": "battery_mv",
    "kind": "gauge",
    "below": 3300,
    "minutes": 60,
    "cohort": "east"
  },
  "emails": [
    "ana@example.com"
  ],
  "zone": "Asia/Manila",
  "enabled": true,
  "created_at": "2026-12-26T01:30:00Z",
  "created_by": "ana",
  "updated_at": "2026-12-26T02:10:00Z",
  "updated_by": "ben",
  "checked_at": "2026-12-26T05:59:12Z",
  "last_email_at": "2026-12-26T04:12:12Z",
  "open": 1
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

### Replace an alert rule

`PUT /api/v1/alert-rules/{id}`

Send all of it. What it had found counts for nothing: what's still wrong is found again.

**Needs:** Operator. An API token needs `metrics:write`.

**Send:** `watch`, `settings`, and if you like `name`, `emails`, `zone`, `enabled`.

```bash
curl -X PUT -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/alert-rules/<id>?project=acme-pumps" \
  -d '{"name": "Weak batteries in the east", "watch": "metric", "settings": {"metric": "battery_mv", "kind": "gauge", "below": 3300, "minutes": 60, "cohort": "east"}, "emails": ["ana@example.com"], "zone": "Asia/Manila"}'
```

<details>
<summary>What each field means</summary>

| Field | Meaning |
|---|---|
| `name` | Named after what it watches if you leave it out. |
| `watch` | One of `silent`, `metric`, `crashes`, `updates`. |
| `settings.hours` | For `silent`: how long a device may go without a check-in. |
| `settings.metric` | For `metric`: its name on devices. |
| `settings.kind` | For `metric`, `gauge` by default. A counter counts what was added since the report before. One of `gauge`, `counter`. |
| `settings.below` | For `metric`: a value under this counts, in the unit that devices send. |
| `settings.above` | For `metric`: a value over this counts. Give `below`, `above` or both. |
| `settings.minutes` | For `metric`: how long it has to last before anyone hears of it. |
| `settings.new_issues` | For `crashes`: each new issue, and one that comes back after it was archived. |
| `settings.per_hour` | For `crashes`: more crashes than this in an hour. |
| `settings.failed` | For `updates`: each device that an update fails on. |
| `settings.paused` | For `updates`: a rollout that pauses itself. |
| `settings.cohort` | Only devices in this cohort, or with "" those in none. |
| `emails` | Who hears of it. Without any, it only shows in the web app and here. |
| `zone` | The time zone for the times in its emails, UTC by default. |
| `enabled` | Whether it's checked. `true` by default. |

</details>

<details>
<summary>The answer, 200</summary>

```json
{
  "id": 4,
  "name": "Weak batteries in the east",
  "watch": "metric",
  "settings": {
    "metric": "battery_mv",
    "kind": "gauge",
    "below": 3300,
    "minutes": 60,
    "cohort": "east"
  },
  "emails": [
    "ana@example.com"
  ],
  "zone": "Asia/Manila",
  "enabled": true,
  "created_at": "2026-12-26T01:30:00Z",
  "created_by": "ana",
  "updated_at": "2026-12-26T02:10:00Z",
  "updated_by": "ben",
  "checked_at": "2026-12-26T05:59:12Z",
  "last_email_at": "2026-12-26T04:12:12Z",
  "open": 1
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

### Delete an alert rule

`DELETE /api/v1/alert-rules/{id}`

What it found goes with it.

**Needs:** Operator. An API token needs `metrics:write`.

```bash
curl -X DELETE -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/alert-rules/<id>?project=acme-pumps"
```

The answer is 204, with no body.

| Status | When |
|---|---|
| 404 | Not found |

### List alerts

`GET /api/v1/alerts`

What the rules found, the newest first.

**Needs:** Viewer. An API token needs `metrics:read`.

| Parameter | Meaning |
|---|---|
| `state` | `open` for what's wrong now, or `over` for the rest. |
| `rule` | Only from this rule, by its `id`. |
| `limit` | 1 to 500. 200 by default |
| `before` | The `next` of the answer before, for the page after it |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/alerts?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "alerts": [
    {
      "id": 211,
      "rule_id": 4,
      "rule_name": "Weak batteries in the east",
      "kind": "device",
      "subject": "dev-0123456789abcdef0123456789abcdef",
      "name": "Pump 12",
      "detail": "3250",
      "event": false,
      "started_at": "2026-12-26T03:11:40Z",
      "ended_at": null,
      "told_at": "2026-12-26T04:12:12Z"
    }
  ]
}
```

</details>

## Monitoring and audit
<!-- icon: lucide/activity -->
<!-- summary: Firmware versions, the audit log, and the server's own measurements. -->

| Call | What it does |
|---|---|
| `GET /api/v1/fleet/versions` | [Count devices by firmware version](#count-devices-by-firmware-version) |
| `GET /api/v1/audit` | [Read the audit log](#read-the-audit-log) |
| `GET /api/v1/audit/{id}` | [Get an audit event](#get-an-audit-event) |
| `GET /api/v1/server/metrics` | [Read the server's own measurements](#read-the-servers-own-measurements) |
| `GET /api/v1/server/unknown-devices` | [List unknown devices](#list-unknown-devices) |
| `POST /api/v1/server/unknown-devices/take-back` | [Take unknown devices back](#take-unknown-devices-back) |
| `POST /api/v1/server/unknown-devices/refuse` | [Refuse unknown devices](#refuse-unknown-devices) |

### Count devices by firmware version

`GET /api/v1/fleet/versions`

**Needs:** Viewer. An API token needs `devices:read`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/fleet/versions?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "versions": [
    {
      "fw_version": "1.4.0",
      "hardware": "nrf52840dk/nrf52840",
      "devices": 250,
      "online": 241
    }
  ]
}
```

</details>

### Read the audit log

`GET /api/v1/audit`

Newest first. A server administrator gets every organization's.

**Needs:** Administrator. An API token needs `settings:read`, for all projects.

| Parameter | Meaning |
|---|---|
| `user` | Only this account |
| `action` | Only this action, such as `device.revoke` |
| `limit` | 1 to 500. 100 by default |
| `before` | An event's `id`, for those older than it |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/audit?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "events": [
    {
      "id": 900,
      "at": "2026-12-17T01:30:00Z",
      "user_id": null,
      "username": "service token portal",
      "via": "api",
      "action": "organization.create",
      "target": "Acme",
      "detail": "with project acme-pumps",
      "remote": "203.0.113.7",
      "organization_id": null,
      "project_id": null
    }
  ]
}
```

</details>

### Get an audit event

`GET /api/v1/audit/{id}`

One event, with its action in words. An organization's administrators get events about their organization; a server administrator gets any event.

**Needs:** Administrator. An API token needs `settings:read`, for all projects.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/audit/<id>?project=acme-pumps"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "id": 900,
  "at": "2026-12-17T01:30:00Z",
  "user_id": null,
  "username": "service token portal",
  "via": "api",
  "action": "organization.create",
  "target": "Acme",
  "detail": "with project acme-pumps",
  "remote": "203.0.113.7",
  "organization_id": null,
  "project_id": null,
  "what": "Added an organization"
}
```

</details>

| Status | When |
|---|---|
| 404 | Not found |

### Read the server's own measurements

`GET /api/v1/server/metrics`

In Prometheus' format.

**Needs:** Server administrator. An API token needs `metrics:read`, for all projects.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/server/metrics"
```

The answer is 200, with the file.

### List unknown devices

`GET /api/v1/server/unknown-devices`

Devices and enrollment keys whose certificates are from this server, which has no record of them. After a restore, they're the ones added since the backup. The last to ask comes first. There's no `next` on the last page.

**Needs:** Server administrator. An API token needs `devices:read`, for all projects.

| Parameter | Meaning |
|---|---|
| `limit` | 1 to 500. 200 by default |
| `before` | The `next` of the answer before, for the page after it |
| `refused` | `true` for the ones that were refused, instead of the ones that wait |

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/server/unknown-devices"
```

<details>
<summary>The answer, 200</summary>

```json
{
  "unknown_devices": [
    {
      "id": "dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718",
      "first_seen_at": "2026-12-17T01:30:00Z",
      "last_seen_at": "2026-12-17T02:30:00Z",
      "hardware": "nrf52840dk/nrf52840",
      "fw_version": "1.4.0",
      "refused_at": null,
      "refused_by": "",
      "kind": "device"
    }
  ],
  "next": "200"
}
```

</details>

### Take unknown devices back

`POST /api/v1/server/unknown-devices/take-back`

They join the project, named after their IDs, and come at their next try, which can take an hour. An enrollment key has each new device wait for approval. Also undoes a refusal.

**Needs:** Server administrator. An API token needs `devices:write`, for all projects.

**Send:** `ids`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/server/unknown-devices/take-back?project=acme-pumps" \
  -d '{"ids": ["dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718"]}'
```

<details>
<summary>What each field means</summary>

| Field | Meaning |
|---|---|
| `ids` | Up to 1,000 of the list's |

</details>

<details>
<summary>The answer, 200</summary>

```json
{
  "ids": [
    "dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718"
  ]
}
```

</details>

### Refuse unknown devices

`POST /api/v1/server/unknown-devices/refuse`

They stay out, such as one that was revoked after the backup.

**Needs:** Server administrator. An API token needs `devices:write`, for all projects.

**Send:** `ids`.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/server/unknown-devices/refuse" \
  -d '{"ids": ["dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718"]}'
```

<details>
<summary>What each field means</summary>

| Field | Meaning |
|---|---|
| `ids` | Up to 1,000 of the list's |

</details>

<details>
<summary>The answer, 200</summary>

```json
{
  "ids": [
    "dev-3f9a1c5e7b2d4860a1b2c3d4e5f60718"
  ]
}
```

</details>
