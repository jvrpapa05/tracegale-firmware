# Uploading from your own tool
<!-- icon: lucide/upload -->
<!-- summary: Upload firmware and start its rollout from an IDE, a build script or any program of yours. -->

An IDE's upload button or a build script can send firmware to Tracegale and roll it out. It takes three calls. If you build in CI, use the
[ready-made script](ci.md) instead.

```mermaid
flowchart LR
    A["1. The ELF file<br/>POST /api/v1/symbols"] --> B["2. The signed image<br/>POST /api/v1/releases"]
    B -- "release.id" --> C["3. The rollout<br/>POST /api/v1/rollouts"]
    C --> D["Devices get it at<br/>their next check-in"]
```

## What the tool has to know

| | Where it comes from |
|---|---|
| **Server** | The address of the web app, such as `https://fleet.example.com:8444` |
| **Token** | An API token, `tg_…`, from your account page, with **Crashes** and **Updates** at **Read and write**. Its account must be an operator or an administrator of the project |
| **Project** | Its short name, on the same page |
| **Hardware** | The name that the devices report, on each device's page |
| **Cohort** | Which devices get it. Empty means **every device** with that hardware |

> [!WARNING]
> Whoever has the token can roll out firmware. Read it from the environment or from a file outside the repository, and never build it into the
> firmware.

## The three calls

This program needs only Python 3. Tracegale's own tests run it as it stands here.

```python
import json
import os
import ssl
import sys
import urllib.error
import urllib.parse
import urllib.request

SERVER = os.environ["TRACEGALE_SERVER"]    # https://fleet.example.com:8444
TOKEN = os.environ["TRACEGALE_TOKEN"]      # tg_...
PROJECT = os.environ["TRACEGALE_PROJECT"]  # The project's short name
CA_FILE = os.environ.get("TRACEGALE_CA")   # Only for a server with its own certificate: server-ca.pem


class NoRedirects(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args):
        return None  # Or the token could go to another server.


opener = urllib.request.build_opener(
    NoRedirects, urllib.request.HTTPSHandler(context=ssl.create_default_context(cafile=CA_FILE)))


def post(path, body, kind="application/octet-stream", **query):
    address = f"{SERVER}{path}?{urllib.parse.urlencode({'project': PROJECT, **query})}"
    request = urllib.request.Request(address, body, {"Authorization": f"Bearer {TOKEN}", "Content-Type": kind})
    try:
        with opener.open(request, timeout=300) as answer:
            return json.load(answer)
    except urllib.error.HTTPError as refused:
        sys.exit(f"{path}: {refused.code}: {refused.read().decode()}")  # The server says why, in words.


elf, image, hardware, cohort = sys.argv[1:]

with open(elf, "rb") as f:
    post("/api/v1/symbols", f.read(), name=os.path.basename(elf))
with open(image, "rb") as f:
    release = post("/api/v1/releases", f.read(), hardware=hardware)["release"]
started = post("/api/v1/rollouts", json.dumps(
    {"release_id": release["id"], "cohort": cohort, "percent": 100, "replace": True}).encode(), "application/json")

print(f"Version {release['version']} is on its way to {started['devices_matching']} devices")
```

```sh
python3 upload.py zephyr.elf zephyr.signed.bin my-board test-bench
```

## Get these right

| Do this | Because |
|---|---|
| **Send `"replace": true`** | It ends the earlier rollouts of the same hardware to the same cohort. Without it they go on. Devices still get the newest, but the web app lists the old one as **Overtaken** beside the new one, as if you had uploaded twice |
| **Read the release's number from `release.id`** | The answer is `{"release": {"id": 7, …}}`. There's no `id` outside of `release` |
| **Send the ELF file first** | Then a crash of the new build can be decoded from the first one on |
| **Name the project** | A token works in every project of its account. With more than one, the server asks which |
| **Ask before an empty cohort** | It reaches every device with that hardware |
| **Raise the version for each build** | A device refuses an older version. It takes another build of the same version, but then nobody can tell the two apart |
| **Take 200 as well as 201** | 200 with `"already_uploaded": true` means that this same file was there already |
| **Show the server's `error`** | It says what's wrong in words, such as which projects the account has |

## Did the devices take it?

`GET /api/v1/rollouts/{id}` says how many devices have `installed` it or `failed`, and lists each with the reason. The number is
`rollout.id` in the answer to the third call. A device has to check in first, so it can take a while.

The [API's reference](https://jvrpapa05.github.io/tracegale-firmware/reference/api/releases-and-rollouts/) has every call, with its fields
and answers.
