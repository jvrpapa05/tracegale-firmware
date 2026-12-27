#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""Finishes the docs site that Zensical built, so that it loads nothing from anywhere else:

- the two libraries the theme would fetch from unpkg.com, for diagrams and for enlarging pictures, are put beside the pages, pinned by hash;
- any other script, style or font from another address fails the build;
- each page is also there as plain Markdown, listed in llms.txt, for coding agents and other programs.

With --server it also gets ready to be served by a Tracegale server, under /docs/:

- scripts.txt lists the hashes of the pages' own inline scripts, which are the only ones the server's security policy then lets run;
- help.json says which page each of the web view's help links goes to;
- text files also get a compressed copy, since the server sends files as they are.

Usage: docs_finish.py <site folder> <download folder> [--server]
"""
import base64
import gzip
import hashlib
import json
import re
import sys
import tarfile
import urllib.request
from pathlib import Path

from docs_site import SITE, help_pages

# Package, version, npm's integrity hash, and its files: name in the package, name on the site.
PACKAGES = [
    ("mermaid", "12.4.1", "sha512-8uCLCSeow+N6CrNzAB54lbNFipC1DOPXZeOTeSlfvJaNUohg0A9eebmJNxs4Ik/OyEDqmF2thvyCzkwkmNnTtg==", {"dist/mermaid.min.js": "mermaid.min.js", "LICENSE": "mermaid-LICENSE.txt"}),
    ("glightbox", "3.3.1", "sha512-nXoKfJRnQTDaAFAw5799hjpfAAHx5aLvOLG0SIGudeMCwtHgO3P2/avNYapJ+SL4UEZxO2YNBPtq6pzMhSx42g==",
     {"dist/js/glightbox.min.js": "glightbox.min.js", "dist/css/glightbox.min.css": "glightbox.min.css", "LICENSE.md": "glightbox-LICENSE.txt"}),
]
# What the theme's script fetches: its address there, and the file here.
MOVED = {
    "https://unpkg.com/mermaid@12/dist/mermaid.min.js": "mermaid.min.js",
    "https://unpkg.com/glightbox@3/dist/js/glightbox.min.js": "glightbox.min.js",
    "https://unpkg.com/glightbox@3/dist/css/glightbox.min.css": "glightbox.min.css",
}
OUTSIDE = re.compile(r"""<(?:script|img|iframe|source|video|audio)\b[^>]*\bsrc="?(?:https?:)?//[^">\s]+|<link\b(?![^>]*rel="?(?:canonical|alternate))[^>]*href="?(?:https?:)?//[^">\s]+""")
INLINE = re.compile(r"<script(?![^>]*\bsrc=)([^>]*)>(.*?)</script>", re.S)


def fetch(name, version, integrity, downloads):
    """A package from npm, checked against its hash, also when it was downloaded before."""
    path = downloads / f"{name}-{version}.tgz"
    if not path.is_file():
        downloads.mkdir(parents=True, exist_ok=True)
        with urllib.request.urlopen(f"https://registry.npmjs.org/{name}/-/{name}-{version}.tgz", timeout=120) as r:
            path.write_bytes(r.read())
    found = "sha512-" + base64.b64encode(hashlib.sha512(path.read_bytes()).digest()).decode()
    if found != integrity:
        path.unlink()
        raise SystemExit(f"{name} {version} isn't the file expected: {found}")
    return path


def vendor(site, downloads):
    out = site / "assets" / "vendor"
    out.mkdir(parents=True, exist_ok=True)
    for name, version, integrity, files in PACKAGES:
        with tarfile.open(fetch(name, version, integrity, downloads)) as tar:
            for inside, here in files.items():
                (out / here).write_bytes(tar.extractfile(f"package/{inside}").read())
    bundles = list((site / "assets" / "javascripts").glob("bundle.*.min.js"))
    if len(bundles) != 1:
        raise SystemExit(f"Expected one script of the theme's, found {len(bundles)}")
    text = bundles[0].read_text()
    for address, here in MOVED.items():
        if text.count(f'"{address}"') != 1:
            raise SystemExit(f"The theme no longer loads {address} once: look at what it loads now")
        # __md_scope is the site's own root, which every page sets first.
        text = text.replace(f'"{address}"', f'new URL("assets/vendor/{here}",__md_scope).href')
    bundles[0].write_text(text)


def check(site):
    for page in site.rglob("*.html"):
        if m := OUTSIDE.search(page.read_text()):
            raise SystemExit(f"{page.relative_to(site)} loads something from elsewhere: {m.group(0)}")
    for sheet in site.rglob("*.css"):
        if m := re.search(r"(?:@import|url\()\s*[\"']?(?:https?:)?//[^\"')\s]+", sheet.read_text()):
            raise SystemExit(f"{sheet.relative_to(site)} loads something from elsewhere: {m.group(0)}")


def for_agents(site, plain):
    """Puts the pages in plain Markdown beside the site's own, and refuses one whose links lead nowhere."""
    for page in plain.rglob("*"):
        if page.is_file():
            target = site / page.relative_to(plain)
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(page.read_bytes())
    for page in [site / p.relative_to(plain) for p in plain.rglob("*") if p.is_file()]:
        text = re.sub(r"^```.*?^```", "", page.read_text(), flags=re.S | re.M)
        for link in re.findall(r"\]\(([^)\s]+)\)", text):
            here = site / link[len(SITE):] if link.startswith(SITE) else page.parent / link
            if (link.startswith(SITE) or not re.match(r"[a-z]+:|#", link)) and not Path(str(here).partition("#")[0]).exists():
                raise SystemExit(f"{page.relative_to(site)} links to {link}, which isn't there")


def for_server(site):
    (site / "404.html").unlink(missing_ok=True)  # The server has its own.
    hashes = set()
    for page in site.rglob("*.html"):
        for attributes, script in INLINE.findall(page.read_text()):
            if "application/json" not in attributes:
                hashes.add("sha256-" + base64.b64encode(hashlib.sha256(script.encode()).digest()).decode())
    if not 0 < len(hashes) <= 20:  # A page with a script of its own would make the policy long, and isn't expected.
        raise SystemExit(f"{len(hashes)} different inline scripts")
    pages = {slug: page.removesuffix("index.md").removesuffix(".md").rstrip("/") + "/" for slug, page in help_pages().items()}
    for slug, page in pages.items():
        if not (site / page / "index.html").is_file():
            raise SystemExit(f"The help page {slug} should be at {page}, which isn't there")
    for path in list(site.rglob("*")):
        if path.suffix in (".html", ".css", ".js", ".json", ".svg", ".xml") and path.stat().st_size > 1024:
            path.with_name(path.name + ".gz").write_bytes(gzip.compress(path.read_bytes(), 9, mtime=0))
    (site / "scripts.txt").write_text("\n".join(sorted(hashes)) + "\n")
    (site / "help.json").write_text(json.dumps(pages, indent=1, sort_keys=True) + "\n")


def main():
    site, downloads = Path(sys.argv[1]).resolve(), Path(sys.argv[2])
    vendor(site, downloads)
    check(site)
    if "--server" in sys.argv[3:]:
        for_server(site)
    else:
        for_agents(site, site.parent / "plain")
    print(f"The site loads nothing from elsewhere{', and is ready for a server' if '--server' in sys.argv[3:] else ''}.")


if __name__ == "__main__":
    main()
