#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""Writes docs/server/api.md, the API reference, from docs/server/openapi.json. With --check, fails if it's out of date.

A test in server/internal/admin checks that the OpenAPI file has every API call, with the role the server asks for."""
import json
import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
ROLES = {"any": "Any account", "viewer": "Viewer", "operator": "Operator", "admin": "Administrator", "server": "Server administrator"}
TOKENS = {"service": ", or a service token", "deploy": ", or a deploy token"}

INTRO = """# API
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
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/organizations" \\
  -d '{"name": "Acme", "project": {"name": "Pumps", "slug": "acme-pumps"}}'
```

2. Add the customer's first administrator. The answer has a temporary password, shown only this once.

```bash
curl -H "Authorization: Bearer $TOKEN" "$SERVER/api/v1/members?project=acme-pumps" \\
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
"""


def block(language, value):
    text = value if isinstance(value, str) else json.dumps(value, indent=2, ensure_ascii=False)
    return f"```{language}\n{text}\n```\n"


def curl(method, path, op, parameters):
    query = [f"{p['name']}=…" for p in parameters if p["in"] == "query" and p.get("required")]
    if any(p["name"] == "project" and p["in"] == "query" for p in parameters):
        query.append("project=acme-pumps")
    url = re.sub(r"\{(\w+)\}", lambda m: {"project": "acme-pumps", "kind": "gauge", "name": "battery_mv"}.get(m.group(1), "<id>"), path)
    body = op.get("requestBody", {}).get("content", {})
    verb = "" if method == "get" or (method == "post" and body) else f"-X {method.upper()} "
    lines = [f'curl {verb}-H "Authorization: Bearer $TOKEN" "$SERVER{url}{"?" + "&".join(query) if query else ""}"']
    if "application/json" in body:
        lines.append("  -d '" + json.dumps(body["application/json"]["example"], ensure_ascii=False) + "'")
    elif body:
        lines.append("  --data-binary @" + ("zephyr.elf" if path.endswith("symbols") else "zephyr.signed.bin"))
    return " \\\n".join(lines)


def fields(schema, schemas, before=""):
    """A row for each field of a request that has something to say, with those inside another, such as settings.hours."""
    rows = []
    for name, field in schema.get("properties", {}).items():
        inside = field.get("$ref") or field.get("items", {}).get("$ref")
        many = "[]" if "items" in field else ""
        text = field.get("description", "")
        if "enum" in field and not all(f"`{value}`" in text for value in field["enum"]):
            text += (" " if text else "") + "One of " + ", ".join(f"`{value}`" for value in field["enum"]) + "."
        if text:
            rows.append(f"| `{before}{name}` | {text} |")
        if inside:
            rows += fields(schemas[inside.split("/")[-1]], schemas, f"{before}{name}{many}.")
    return rows


def call(path, method, op, common, schemas):
    out = [f"### {op['summary']}", "", f"`{method.upper()} {path}`", ""]
    if "description" in op:
        out += [op["description"], ""]
    out += [f"**Needs:** {ROLES[op['x-role']]}{TOKENS.get(op.get('x-token'), '')}.", ""]
    if op["x-access"] != "any":
        everywhere = ", for all projects" if op.get("x-projects") == "all" else ""
        out[-2] += f" An API token needs `{op['x-access']}`{everywhere}."
    parameters = [common[p["$ref"].split("/")[-1]] if "$ref" in p else p for p in op.get("parameters", [])]
    own = [p for p in parameters if p["in"] == "query" and p["name"] != "project"]
    if own:
        out += ["| Parameter | Meaning |", "|---|---|"] + [f"| `{p['name']}` | {p['description']} |" for p in own] + [""]
    schema = op.get("requestBody", {}).get("content", {}).get("application/json", {}).get("schema", {})
    if "properties" in schema:
        must = [f"`{name}`" for name in schema["properties"] if name in schema.get("required", [])]
        may = [f"`{name}`" for name in schema["properties"] if name not in schema.get("required", [])]
        out += [f"**Send:** {', '.join(must)}" + (f", and if you like {', '.join(may)}" if may else "") + ".", ""]
    out.append(block("bash", curl(method, path, op, parameters)))
    if rows := fields(schema, schemas):
        out += ["<details>", "<summary>What each field means</summary>", "", "| Field | Meaning |", "|---|---|", *rows, "", "</details>", ""]
    good = next(code for code in op["responses"] if code.startswith("2"))
    media = op["responses"][good].get("content", {})
    example = media.get("application/json", {}).get("example")
    if example is not None:
        out += ["<details>", f"<summary>The answer, {good}</summary>", "", block("json", example), "</details>", ""]
    else:
        out += [f"The answer is {good}, {'with the file' if media else 'with no body'}.", ""]
    others = [(code, r["description"]) for code, r in op["responses"].items() if code not in (good, "default")]
    if others:
        out += ["| Status | When |", "|---|---|"] + [f"| {code} | {text} |" for code, text in others] + [""]
    return "\n".join(out)


def page(spec):
    out = [INTRO]
    for tag in spec["tags"]:
        ops = [(path, method, op) for path, item in spec["paths"].items() for method, op in item.items() if tag["name"] in op["tags"]]
        out += [f"## {tag['name']}", f"<!-- icon: {tag['x-icon']} -->", f"<!-- summary: {tag['description']} -->", "",
                "| Call | What it does |", "|---|---|"]
        out += [f"| `{m.upper()} {p}` | [{op['summary']}](#{re.sub(r'[^a-z0-9 -]', '', op['summary'].lower()).replace(' ', '-')}) |" for p, m, op in ops]
        out += [""] + [call(*o, spec["components"]["parameters"], spec["components"]["schemas"]) for o in ops]
    return re.sub(r"\n{3,}", "\n\n", "\n".join(out)).rstrip() + "\n"


def main():
    text = page(json.loads((REPO / "docs/server/openapi.json").read_text()))
    target = REPO / "docs/server/api.md"
    if "--check" in sys.argv:
        if not target.exists() or target.read_text() != text:
            raise SystemExit("docs/server/api.md is out of date. Run scripts/api_docs.py")
        return
    target.write_text(text)


if __name__ == "__main__":
    main()
