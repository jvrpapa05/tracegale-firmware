#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""Uploads a signed firmware image to a Tracegale server and rolls it out, or reports a rollout's devices.

For CI: the GitHub Actions in this folder run it, and any other CI can run it the same way. It needs only Python 3.8 or
later, with nothing to install. It never waits for devices: a rollout runs for as long as the devices take, and what
counts as a passing test is for your own test harness to decide, with the status command.

    tracegale_deploy.py deploy --server URL --image zephyr.signed.bin --hardware NAME --cohort NAME [--elf zephyr.elf]
    tracegale_deploy.py status --server URL --rollout ID

The token comes from TRACEGALE_DEPLOY_TOKEN, never from the command line, where other users of the machine could see
it. A deploy token is made under Updates, Deploy tokens; an account's API token works as well.
"""

import argparse
import json
import os
import ssl
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

ATTEMPTS = 4
TIMEOUT_S = 120


class Failed(Exception):
    """Something the person running the step must fix, or a server that didn't answer."""


# Said when a web page answers instead of the API: a sign-in page in front of the server answers 200 with HTML.
GATE = ("the server answered with a web page, not Tracegale's API. Is a login gate in front of it, such as Pangolin, "
        "Cloudflare Access or Authelia? Let requests with an Authorization header through to the admin API, or reach the "
        "server from inside, with a self-hosted runner")


class _NoRedirects(urllib.request.HTTPRedirectHandler):
    """Tracegale's API never redirects. A login gate in front of it does, to a page of its own, and urllib would hand the token to that
    page's host, whoever's it is."""

    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return None


class Api:
    def __init__(self, server, token, ca_pem=None, ca_file=None):
        url = urllib.parse.urlsplit(server.strip())
        if url.scheme != "https" or not url.netloc:
            raise Failed(f"the server's address must start with https://, such as https://fleet.example.com:8444, not {server!r}")
        self.base = f"https://{url.netloc}{url.path.rstrip('/')}"
        if not token:
            raise Failed("no token: set TRACEGALE_DEPLOY_TOKEN, from a secret in your CI")
        self.token = token.strip()
        self.context = ssl.create_default_context()
        if ca_file:
            self.context = ssl.create_default_context(cafile=ca_file)
        elif ca_pem and ca_pem.strip():
            self.context = ssl.create_default_context(cadata=ca_pem.strip() + "\n")
        self.opener = urllib.request.build_opener(_NoRedirects, urllib.request.HTTPSHandler(context=self.context))

    def call(self, method, path, body=None, content_type=None, ok=(200, 201, 204)):
        """Makes one request, trying again when the server or the network is briefly away. Returns (status, JSON)."""
        headers = {"Authorization": f"Bearer {self.token}", "Accept": "application/json", "User-Agent": "tracegale-deploy"}
        if content_type:
            headers["Content-Type"] = content_type
        for attempt in range(1, ATTEMPTS + 1):
            request = urllib.request.Request(self.base + path, data=body, method=method, headers=headers)
            try:
                with self.opener.open(request, timeout=TIMEOUT_S) as response:
                    raw = response.read()
                    answer = _json(raw)
                    if answer is None:
                        raise Failed(GATE)
                    return response.status, answer
            except urllib.error.HTTPError as e:
                if 300 <= e.code < 400:
                    raise Failed(f"{method} {path}: {e.code}, which sends this elsewhere: {GATE}") from None
                raw = e.read()
                answer = _json(raw)
                if answer is None:
                    if raw.lstrip()[:1] == b"<":
                        raise Failed(f"{method} {path}: {e.code}: {GATE}") from None
                    answer = {}
                if e.code in ok:
                    return e.code, answer
                if e.code in (429, 502, 503, 504) and attempt < ATTEMPTS:
                    _wait(attempt, f"the server answered {e.code}")
                    continue
                raise Failed(f"{method} {path}: {e.code}: {answer.get('error') or e.reason}") from None
            except (urllib.error.URLError, TimeoutError, ConnectionError) as e:
                reason = getattr(e, "reason", e)
                if isinstance(reason, ssl.SSLCertVerificationError) or isinstance(e, ssl.SSLCertVerificationError):
                    # Trying again can't help.
                    raise Failed(f"the server's certificate isn't trusted ({getattr(reason, 'verify_message', reason)}). If the server "
                                 "uses its own certificate rather than a public one, pass its certificate authority, server-ca.pem "
                                 "from its web app, as server-ca (TRACEGALE_SERVER_CA)") from None
                if attempt < ATTEMPTS:
                    _wait(attempt, f"can't reach the server: {getattr(e, 'reason', e)}")
                    continue
                raise Failed(f"can't reach {self.base}: {getattr(e, 'reason', e)}") from None
        raise Failed("unreachable")


def _json(raw):
    """The answer's JSON object, {} for an empty answer, or None for anything else, such as a web page."""
    try:
        value = json.loads(raw or b"{}")
    except ValueError:
        return None
    return value if isinstance(value, dict) else None


def _wait(attempt, why):
    delay = 5 * 2 ** (attempt - 1)
    print(f"  {why}; trying again in {delay} s", file=sys.stderr)
    time.sleep(delay)


def _output(**values):
    """Hands values on to later steps, in GitHub Actions."""
    path = os.environ.get("GITHUB_OUTPUT")
    if path:
        with open(path, "a", encoding="utf-8") as out:
            for name, value in values.items():
                out.write(f"{name}={value}\n")


def _summary(text):
    path = os.environ.get("GITHUB_STEP_SUMMARY")
    if path:
        with open(path, "a", encoding="utf-8") as out:
            out.write(text + "\n")


def _query(**values):
    return urllib.parse.urlencode({k: v for k, v in values.items() if v})


def deploy(api, args):
    try:
        with open(args.image, "rb") as f:
            image = f.read()
    except OSError as e:
        raise Failed(f"can't read the image {args.image}: {e.strerror}. Upload zephyr.signed.bin from the build's zephyr folder") from None
    if not 1 <= args.percent <= 100:
        raise Failed("percent is from 1 to 100")
    if not 0 <= args.pause_after_failures <= 1000000:
        raise Failed("pause-after-failures is from 0 to 1000000")
    if args.elf:
        # First, so a crash from the new build can be decoded as soon as it arrives, and a failure here starts nothing.
        upload_elf(api, args.elf)

    status, out = api.call("POST", "/api/v1/releases?" + _query(hardware=args.hardware, note=args.note), image, "application/octet-stream")
    release = out["release"]
    again = bool(out.get("already_uploaded"))
    print(f"Release {release['id']}: version {release['version']} for {release['hardware']}"
          + (", uploaded before" if again else ", uploaded") + f", {release['size']} bytes")
    _output(**{"release-id": release["id"], "version": release["version"]})
    lines = [f"### Tracegale", f"- Release {release['id']}: version `{release['version']}` for `{release['hardware']}`"]

    rollout = None
    if args.cohort is not None:
        cohort = args.cohort.strip()
        if again:
            # A job run again keeps the rollout it started the first time, so devices aren't sent the same image twice.
            _, detail = api.call("GET", f"/api/v1/releases/{release['id']}")
            for o in detail.get("rollouts", []):
                if o.get("cohort") == cohort and o.get("state") in ("running", "paused"):
                    rollout = o
                    print(f"Rollout {o['id']} of this release to {cohort} is already {o['state']}: left as it is")
                    break
        if rollout is None:
            rollout_request = {"release_id": release["id"], "cohort": cohort, "percent": args.percent, "replace": not args.keep_others}
            if args.pause_after_failures:
                # Only when asked, so the default works with servers older than the setting.
                rollout_request["pause_after_failures"] = args.pause_after_failures
            body = json.dumps(rollout_request)
            _, out = api.call("POST", "/api/v1/rollouts", body.encode(), "application/json")
            rollout = out["rollout"]
            print(f"Rollout {rollout['id']}: {args.percent}% of {cohort or 'every device'}, "
                  f"{out.get('devices_matching', 0)} matching devices"
                  + ("" if args.keep_others else ", replacing earlier rollouts to them"))
            if not out.get("devices_matching"):
                print(f"  No device reports the hardware {release['hardware']!r} in the cohort {cohort!r} yet. Each device's page "
                      "shows its hardware name and cohort.", file=sys.stderr)
        url = f"{api.base}/rollouts/{rollout['id']}"
        _output(**{"rollout-id": rollout["id"], "rollout-url": url})
        lines.append(f"- [Rollout {rollout['id']}]({url}) to {cohort or 'every device'}, {rollout['percent']}%")

    if args.keep > 0 and release.get("deploy_token_id"):
        prune(api, release, args.keep)
    _summary("\n".join(lines))


def upload_elf(api, path):
    """Uploads the build's ELF file, which the server decodes the build's crash reports with."""
    try:
        with open(path, "rb") as f:
            elf = f.read()
    except OSError as e:
        raise Failed(f"can't read the ELF file {path}: {e.strerror}. It's zephyr.elf, beside zephyr.signed.bin") from None
    try:
        _, out = api.call("POST", "/api/v1/symbols?" + _query(name=os.path.basename(path)), elf, "application/octet-stream")
    except Failed as e:
        if ": 403:" in str(e):
            raise Failed(f"{e}. Deploy tokens upload symbol files from Tracegale 1.0.0-rc.13: upgrade the server, or leave out the ELF file") from None
        raise
    f = out.get("symbol_file", {})
    print(f"Symbol file {f.get('build_id', '?')[:12]}: " + ("uploaded before" if out.get("already_uploaded") else "uploaded")
          + (f", {out['crashes_requeued']} waiting crashes queued to decode" if out.get("crashes_requeued") else ""))


def all_releases(api):
    """Every release, a page at a time. A server before 1.0.0-rc.32 gives the newest 200 and no next."""
    found, before = {}, None
    while True:
        _, out = api.call("GET", "/api/v1/releases" + ("?" + _query(before=before) if before else ""))
        fresh = {r["id"]: r for r in out.get("releases", []) if r["id"] not in found}
        found.update(fresh)
        before = out.get("next")
        if not before or not fresh:
            return found.values()


def prune(api, release, keep):
    """Deletes this token's older releases for the same hardware, past the newest few, that no rollout is using."""
    mine = sorted((r for r in all_releases(api) if r.get("deploy_token_id") == release["deploy_token_id"]
                   and r.get("hardware") == release["hardware"]), key=lambda r: r["id"], reverse=True)
    for old in mine[keep:]:
        if old["id"] == release["id"] or old.get("live_rollouts"):
            continue
        try:
            api.call("DELETE", f"/api/v1/releases/{old['id']}")
            print(f"Deleted release {old['id']} (version {old['version']}), keeping the newest {keep}")
        except Failed as e:
            print(f"  Release {old['id']} wasn't deleted: {e}", file=sys.stderr)


def status(api, args):
    _, out = api.call("GET", f"/api/v1/rollouts/{args.rollout}")
    o = out["rollout"]
    devices = out.get("devices", [])
    counts = {"offered": 0, "installed": 0, "failed": 0}
    print(f"Rollout {o['id']}: version {o['version']} for {o['hardware']}, {o['percent']}% of {o['cohort'] or 'every device'}, {o['state']}")
    print(f"{out.get('devices_reached', 0)} of {out.get('devices_matching', 0)} matching devices reached")
    for d in devices:
        state = d.get("state", "")
        counts[state] = counts.get(state, 0) + 1
        progress = ""
        if state == "offered" and d.get("size"):
            progress = f", {100 * d.get('downloaded', 0) // d['size']}% downloaded"
        outcome = d.get("last_outcome_name") or ""
        print(f"  {d['device_id']}: {state}{progress}{', last outcome ' + outcome if outcome else ''}")
    if args.json:
        with open(args.json, "w", encoding="utf-8") as f:
            json.dump(out, f, indent=2)
    _output(state=o["state"], reached=out.get("devices_reached", 0), matching=out.get("devices_matching", 0), **counts)
    _summary(f"### Tracegale rollout {o['id']}\n{counts['installed']} installed, {counts['offered']} still offered, "
             f"{counts['failed']} failed, of {out.get('devices_reached', 0)} reached")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--server", default=os.environ.get("TRACEGALE_SERVER"),
                        help="the admin address, such as https://fleet.example.com:8444 (or TRACEGALE_SERVER)")
    parser.add_argument("--ca-file", help="the server's certificate authority, server-ca.pem, if it doesn't use a public certificate. "
                        "TRACEGALE_SERVER_CA may hold its contents instead")
    commands = parser.add_subparsers(dest="command", required=True)
    d = commands.add_parser("deploy", help="upload an image, and roll it out to a cohort")
    d.add_argument("--image", required=True, help="the signed image: build/<app>/zephyr/zephyr.signed.bin")
    d.add_argument("--hardware", required=True, help="the hardware name the devices report, CONFIG_TRACEGALE_HARDWARE")
    d.add_argument("--cohort", help="roll it out to this cohort. Leave out to upload only")
    d.add_argument("--percent", type=int, default=100, help="of the cohort, 100 by default")
    d.add_argument("--pause-after-failures", type=int, default=0, help="pause the rollout once this many devices fail; 0, the default, never")
    d.add_argument("--note", default="", help="shown with the release, such as the commit")
    d.add_argument("--elf", help="also upload the build's ELF file, build/<app>/zephyr/zephyr.elf, so its crash reports are decoded")
    d.add_argument("--keep-others", action="store_true", help="leave earlier rollouts to the cohort running, rather than ending them")
    d.add_argument("--keep", type=int, default=5, help="keep this token's newest N releases for the hardware and delete older "
                   "unused ones, 5 by default; 0 keeps all")
    s = commands.add_parser("status", help="report a rollout's devices, without judging them")
    s.add_argument("--rollout", type=int, required=True)
    s.add_argument("--json", help="also write the whole answer to this file")
    args = parser.parse_args(argv)
    try:
        if not args.server:
            raise Failed("no server: pass --server, or set TRACEGALE_SERVER")
        api = Api(args.server, os.environ.get("TRACEGALE_DEPLOY_TOKEN", ""), os.environ.get("TRACEGALE_SERVER_CA"), args.ca_file)
        deploy(api, args) if args.command == "deploy" else status(api, args)
    except Failed as e:
        print(f"::error::Tracegale: {e}" if os.environ.get("GITHUB_ACTIONS") else f"error: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
