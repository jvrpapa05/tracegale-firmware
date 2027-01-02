#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""Assembles the docs site's sources into one folder for Zensical, from the files that are already kept up to date:

- website/: the site's own pages (home, install, how it works) and zensical.toml, whose nav this fills in;
- the in-app Help guides (server/internal/admin/help), as Get started and How-to guides, with their pictures;
- the firmware, server and protocol guides (docs/*/README.md), split into one reference page per section;
- the board list and the test reports.

Nothing is written twice by hand: the Help in the web view and the site stay the same. Links are rewritten for the site:
within a split guide to the page that now holds the section, to another guide's section likewise, and to anything else in
the repository to its page on GitHub.

docs_enrich.py then turns each page's plain Markdown into the site's components: tabs, notes, figures, checklists, icons.

Every page is also written as plain Markdown into plain/, beside an index of them all, llms.txt (https://llmstxt.org), for coding
agents and other programs: a page's address with .md at its end instead of a slash.

With --server it's the site a Tracegale server has under /docs/: the link at the top right goes back to the server's own pages.

Usage: docs_site.py <repository> <output folder> [--server]
"""
import re
import shutil
import sys
from pathlib import Path

from docs_enrich import Page, enrich, meta

GITHUB = "https://github.com/jvrpapa05"
# The Help guides link to the site itself where the web view has no page for it.
SITE = "https://jvrpapa05.github.io/tracegale-firmware/"
# The site is published from the public firmware repository. The server's code is in its private repository, so a link to
# it from the site would be broken for readers: it becomes plain text.
PRIVATE_PATHS = ("server/", "tools/mcp/")

# The Help guides, in the order a new user meets them. The first five are the getting-started path.
GET_STARTED = [
    "01-getting-started",
    "02-add-device",
    "03-firmware",
    "05-symbol-files",
    "06-crashes",
]
GUIDES = [
    "07-updates",
    "04-port-to-a-board",
    "08-metrics",
    "13-dashboards",
    "14-alerts",
    "09-logs",
    "10-accounts",
    "11-remote-access",
    "15-backups",
    "12-troubleshooting",
]

# Guides about the firmware that stand on their own: site page, source.
EXTRA_GUIDES = {"ci.md": "docs/firmware/ci.md", "upload-tool.md": "docs/firmware/upload-tool.md",
                "without-zephyr.md": "docs/firmware/without-zephyr.md",
                "upgrading.md": "docs/firmware/upgrading.md"}

# Whole files that are reference pages: source, site page.
REFERENCE_PAGES = {"docs/protocol/specification.md": "reference/protocol/specification.md",
                   "docs/firmware/boards.md": "boards.md", "docs/firmware/errors.md": "errors.md",
                   "docs/firmware/known-limits.md": "known-limits.md"}

# The guides split into reference pages: source, site folder, title of their section in the navigation.
REFERENCE = [
    ("docs/firmware/README.md", "reference/firmware", "Firmware"),
    ("docs/server/README.md", "reference/server", "Server"),
    ("docs/server/api.md", "reference/api", "API"),
    ("docs/protocol/README.md", "reference/protocol", "Protocol"),
]


def help_pages():
    """Each Help guide's page on the site."""
    return {name: f"get-started/{name[3:]}.md" for name in GET_STARTED} | {name: f"guides/{name[3:]}.md" for name in GUIDES}


def slugify(text):
    """Python-Markdown's anchor for a heading, as Zensical makes them."""
    text = re.sub(r"`|\*|_(?=\w)|(?<=\w)_", "", text)
    text = re.sub(r"[^\w\s-]", "", text).strip().lower()
    return re.sub(r"[-\s]+", "-", text)


def title_of(markdown):
    m = re.search(r"^# (.+)$", markdown, re.M)
    return m.group(1).strip() if m else "Untitled"


def split_guide(text):
    """A guide's introduction and its "## " sections, as (title, body) pairs; code blocks are left alone."""
    lines, sections, current, fence = text.splitlines(), [], ("", []), False
    for line in lines:
        if line.startswith("```"):
            fence = not fence
        if not fence and line.startswith("## "):
            sections.append(current)
            current = (line[3:].strip(), [])
            continue
        current[1].append(line)
    sections.append(current)
    return sections


def github_url(path):
    """A repository file's page on GitHub, or None for the server's code, whose repository is private."""
    if path.startswith(PRIVATE_PATHS):
        return None
    kind = "tree" if not Path(path).suffix else "blob"
    return f"{GITHUB}/tracegale-firmware/{kind}/main/{path}"


def cards(entries):
    """A grid of cards, one for each (title, link, icon, summary)."""
    out = ['<div class="grid cards" markdown>', ""]
    for title, link, icon, summary in entries:
        out += [f"-   :{icon.replace('/', '-')}:{{ .lg .middle }} **[{title}]({link})**", "", "    ---", "", f"    {summary}", ""]
    return "\n".join(out + ["</div>"])


class Site:
    def __init__(self, repo, out):
        self.repo, self.out = repo, out
        # (source path, anchor) -> site page and anchor, for every section of every split guide.
        self.anchors = {}
        # Source file -> site page, for whole files.
        self.pages = {**REFERENCE_PAGES, **{source: page for page, source in EXTRA_GUIDES.items()}}
        self.nav = {}
        # Site page -> its text before it's made pretty.
        self.plain = {}

    def write(self, page, text, icon=None, after=""):
        """Writes a page made from a guide. `after` is added at its end as it is."""
        self.plain[page] = meta(text)
        text, _ = enrich(page, text, icon)
        target = self.out / page
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(text + after)

    def card(self, source, title, link, text):
        """A page's card for its section's first page, from the markers under its heading."""
        found, _ = meta(text)
        if "icon" not in found or "summary" not in found:
            raise SystemExit(f'{source}: "{title}" needs <!-- icon: ... --> and <!-- summary: ... --> under its heading')
        return title, link, found["icon"], found["summary"]

    def relative(self, from_page, to_page):
        return Path(*[".."] * (len(Path(from_page).parts) - 1), to_page).as_posix() if to_page else ""

    def rewrite_links(self, text, source, page):
        """Rewrites a page's links from the repository's layout to the site's."""
        source_dir = Path(source).parent

        def fix(m):
            label, target = m.group(1), m.group(2)
            if target.startswith(SITE):
                return f"[{label}]({self.relative(page, target[len(SITE):].strip('/') + '.md')})"
            if re.match(r"[a-z]+:", target):
                return m.group(0)
            path_part, _, anchor = target.partition("#")
            if not path_part:
                resolved = source
            else:
                resolved = (source_dir / path_part).as_posix()
                resolved = str(Path(resolved)).replace("\\", "/")
                parts = []
                for part in resolved.split("/"):
                    if part == "..":
                        parts.pop() if parts else None
                    elif part != ".":
                        parts.append(part)
                resolved = "/".join(parts)
            if anchor and (resolved, anchor) in self.anchors:
                to_page, to_anchor = self.anchors[(resolved, anchor)]
                link = self.relative(page, to_page) + (f"#{to_anchor}" if to_anchor else "")
                return f"[{label}]({link})"
            if resolved in self.pages:
                link = self.relative(page, self.pages[resolved]) + (f"#{anchor}" if anchor else "")
                return f"[{label}]({link})"
            if (self.repo / resolved).exists():
                url = github_url(resolved)
                if url is None:
                    return label
                return f"[{label}]({url}{'#' + anchor if anchor else ''})"
            return m.group(0)

        return re.sub(r"(?<!!)\[([^\]]*)\]\(([^)\s]+)\)", fix, text)

    def plan_reference(self):
        """Decides every reference page and the anchors each section moves to, before any page is written."""
        for source, folder, _ in REFERENCE:
            text = (self.repo / source).read_text()
            self.pages[source] = f"{folder}/index.md"
            for title, body in split_guide(text)[1:]:
                page = f"{folder}/{slugify(title)}.md"
                self.anchors[(source, slugify(title))] = (page, "")
                fence = False
                for line in body:
                    if line.startswith("```"):
                        fence = not fence
                    if not fence and line.startswith("### "):
                        self.anchors[(source, slugify(line[4:]))] = (page, slugify(line[4:]))

    def reference(self):
        nav = []
        for source, folder, label in REFERENCE:
            text = (self.repo / source).read_text()
            sections = split_guide(text)
            intro_title = title_of(text)
            intro_body = "\n".join(line for line in sections[0][1] if not line.startswith("# "))
            entries = [f'"{folder}/index.md"']
            listing = cards(self.card(source, t, f"{slugify(t)}.md", "\n".join(body)) for t, body in sections[1:])
            self.write(f"{folder}/index.md", self.rewrite_links(f"# {intro_title}\n{intro_body}\n", source, f"{folder}/index.md"),
                       after=f"\n## In this section\n\n{listing}\n")
            for title, body in sections[1:]:
                page = f"{folder}/{slugify(title)}.md"
                content = "\n".join(re.sub(r"^### ", "## ", line) for line in body)
                self.write(page, self.rewrite_links(f"# {title}\n{content}\n", source, page))
                entries.append(f'"{page}"')
            nav.append((label, entries))
        return nav

    def specification(self):
        """The protocol's specification, whole, as one page beside the protocol guide's. The PDF is printed next to it by
        scripts/docs-site.sh."""
        sys.path.insert(0, str(self.repo / "scripts"))
        import protocol_spec
        source, page = "docs/protocol/specification.md", "reference/protocol/specification.md"
        text = protocol_spec.site_markdown((self.repo / source).read_text())
        self.write(page, self.rewrite_links(text, source, page), icon="lucide/file-text")
        return f'{{ "Specification" = "{page}" }}'

    def help_guides(self):
        help_dir = self.repo / "server/internal/admin/help"
        images = self.out / "assets/help"
        images.mkdir(parents=True, exist_ok=True)
        for picture in (help_dir / "images").iterdir():
            shutil.copy(picture, images / picture.name)
        homes = help_pages()
        for name, page in homes.items():
            self.pages[f"server/internal/admin/help/{name}.md"] = page
        listed = {"get-started": [], "guides": []}
        for name, page in homes.items():
            source = f"server/internal/admin/help/{name}.md"
            text = (help_dir / f"{name}.md").read_text()
            text = re.sub(r"<!-- include-site: ([\w/-]+\.md) -->", lambda m: (self.repo / "website/includes" / m.group(1)).read_text().strip(), text)
            listed[page.split("/")[0]].append(self.card(source, title_of(text), page.split("/")[1], text))
            text = re.sub(r"<!-- order: .*? -->\n", "", text)
            depth = "../" * (len(Path(page).parts) - 1)
            text = re.sub(r"\]\(images/", f"]({depth}assets/help/", text)
            # The in-app Help links its own pages by file name.
            text = re.sub(r"\]\((\d\d-[a-z0-9-]+)\.md(#[^)]*)?\)",
                          lambda m: f"]({self.relative(page, homes.get(m.group(1), ''))}{m.group(2) or ''})", text)
            self.write(page, self.rewrite_links(text, source, page))
        for page, source in EXTRA_GUIDES.items():
            text = (self.repo / source).read_text()
            listed["guides"].append(self.card(source, title_of(text), f"../{page}", text))
        install = (self.out / "get-started/install.md").read_text()
        listed["get-started"].insert(0, (title_of(install), "install.md", "lucide/server", "One command on Linux or Windows, and about five minutes."))
        vps = (self.out / "get-started/vps.md").read_text()
        listed["get-started"].insert(1, (title_of(vps), "vps.md", "lucide/cloud", "From an empty rented server to a web address with HTTPS."))
        # The first pages of the two sections are in website/docs; the cards go where they say.
        for folder, entries in listed.items():
            index = self.out / folder / "index.md"
            index.write_text(index.read_text().replace("<!-- cards -->", cards(entries)))
        return (['"get-started/index.md"', '"get-started/install.md"', '"get-started/vps.md"'] + [f'"{homes[n]}"' for n in GET_STARTED],
                ['"guides/index.md"'] + [f'"{homes[n]}"' for n in GUIDES] + [f'"{page}"' for page in EXTRA_GUIDES])

    def boards_and_reports(self):
        reports = sorted((self.repo / "docs/reports").glob("*.md"), reverse=True)
        index = (self.repo / "docs/reports/README.md").read_text()
        wrong = [r.name for r in reports if r.name != "README.md" and len(re.findall(rf"^\| 20.*\]\({re.escape(r.name)}\)", index, re.M)) != 1]
        if wrong:
            raise SystemExit(f"docs/reports/README.md must list each report once: {', '.join(wrong)}")
        for report in reports:
            self.pages[f"docs/reports/{report.name}"] = "reports/index.md" if report.name == "README.md" else f"reports/{report.name}"
        for page, source in {**{page: source for source, page in REFERENCE_PAGES.items()}, **EXTRA_GUIDES}.items():
            self.write(page, self.rewrite_links((self.repo / source).read_text(), source, page), icon="lucide/circuit-board")
        entries = []
        for report in reports:
            page = self.pages[f"docs/reports/{report.name}"]
            text = self.rewrite_links(report.read_text(), f"docs/reports/{report.name}", page)
            if report.name != "README.md":
                text = headline(report.name, text)
            self.write(page, text, icon="lucide/flask-conical")
            entries.append(f'"{page}"')
        return ['"reports/index.md"'] + [e for e in entries if e != '"reports/index.md"']


def headline(name, text):
    """A report's headline, all that stands before its first section, as a note."""
    m = re.search(r"^\*\*Headline:\*\* (.*?)(?=^## )", text, re.M | re.S)
    if not m:
        raise SystemExit(f"{name}: no **Headline:** before the first section")
    note = ["> [!SUMMARY]"] + [f"> {line}" for line in ("**In short.** " + m.group(1).rstrip()).splitlines()]
    return text[:m.start()] + "\n".join(note) + "\n\n" + text[m.end():]


def includes(site):
    """Replaces "<!-- include: <file>#<section> -->" in the site's own pages with that section of a guide, its subsections
    raised a level, so a page can show, for example, the protocol's diagrams without a copy of them."""
    for page_path in site.out.rglob("*.md"):
        text = page_path.read_text()
        if "<!-- include:" not in text:
            continue
        page = page_path.relative_to(site.out).as_posix()

        def fill(m):
            source, anchor = m.group(1), m.group(2)
            for title, body in split_guide((site.repo / source).read_text())[1:]:
                if slugify(title) == anchor:
                    content = "\n".join(re.sub(r"^### ", "## ", line) for line in body)
                    return "\n".join(Page(page).render(site.rewrite_links(meta(content)[1], source, page).splitlines()))
            raise SystemExit(f"{page}: no section {anchor} in {source}")
        page_path.write_text(re.sub(r"<!-- include: ([^#\s]+)#([\w-]+) -->", fill, text))


# What goes wrong for a program written from memory instead of from the pages, first in the index.
FOR_AGENTS = f"""\
- To upload firmware from a tool or a script, read [Uploading from your own tool]({SITE}upload-tool.md) first. It has a program that works as it stands.
- The API's machine-readable description, for every call: [openapi.json](https://raw.githubusercontent.com/jvrpapa05/tracegale-firmware/main/docs/server/openapi.json).
- To write the device side for a system that isn't Zephyr, read [Tracegale without Zephyr]({SITE}without-zephyr.md) and the [protocol's specification]({SITE}reference/protocol/specification.md).
- Everyone runs a server of their own, so ask for its address, the project's short name and a token. Examples use `https://fleet.example.com`.
- These pages describe the newest release. A server has the documentation of its own version under `/docs/`.
"""


def flat(sections):
    """The navigation with the parts of a part beside it, and each part's pages in order."""
    for title, entries in sections:
        entries = [entries] if isinstance(entries, str) else entries
        yield title, [re.findall(r'"([^"]+\.md)"', e)[-1] for e in entries if not isinstance(e, tuple)]
        yield from flat((f"{title}: {e[0]}", e[1]) for e in entries if isinstance(e, tuple))


def for_agents(site, sections, folder, description):
    """Writes each page as plain Markdown, and llms.txt, which lists them."""
    index = ["# Tracegale", "", f"> {description}", "", FOR_AGENTS]
    for title, pages in flat(sections):
        # The convention's name for what can be left out.
        index += [f"## {'Optional' if title == 'Test reports' else title}", ""]
        for page in pages:
            if page in site.plain:
                found, text = site.plain[page]
            else:
                # One of the site's own pages, in website/docs. What's between its first dashes is for the site.
                found, text = {}, re.sub(r"\A---\n.*?\n---\n", "", (site.out / page).read_text(), flags=re.S)
            target = folder / page
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(text.strip() + "\n")
            summary = f": {found['summary']}" if found.get("summary") else ""
            name = re.sub(r"\s*\{[^}]*\}$", "", title_of(text))  # Without the classes for the site.
            index.append(f"- [{name}]({SITE}{page}){summary}")
        index.append("")
    (folder / "llms.txt").write_text("\n".join(index))


def toml_nav(sections):
    lines = ["nav = ["]
    for title, entries in sections:
        if isinstance(entries, str):
            lines.append(f'  {{ "{title}" = {entries} }},')
        else:
            lines.append(f'  {{ "{title}" = [')
            for entry in entries:
                if isinstance(entry, tuple):
                    lines.append(f'    {{ "{entry[0]}" = [{", ".join(entry[1])}] }},')
                else:
                    lines.append(f"    {entry},")
            lines.append("  ] },")
    lines.append("]")
    return "\n".join(lines)


def main():
    repo, out = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
    source = repo / "website"
    if out.exists():
        shutil.rmtree(out)
    shutil.copytree(source / "docs", out / "docs")
    shutil.copytree(source / "includes", out / "includes")
    site = Site(repo, out / "docs")
    site.plan_reference()
    get_started, guides = site.help_guides()
    reports = site.boards_and_reports()
    reference = site.reference()
    # The specification goes second in the protocol's section, after the guide's introduction.
    for label, entries in reference:
        if label == "Protocol":
            entries.insert(1, site.specification())
    includes(site)
    sections = [
        ("Home", '"index.md"'),
        ("Get started", get_started),
        ("How-to guides", guides),
        ("How it works", ['"concepts/how-it-works.md"']),
        ("Reference", ['"reference/index.md"'] + reference + ['"boards.md"', '"errors.md"', '"known-limits.md"']),
        ("Test reports", reports),
    ]
    config = (source / "zensical.toml").read_text()
    for_agents(site, sections, out / "plain", re.search(r'^site_description = "(.*)"$', config, re.M).group(1))
    config = config.replace("\n#@NAV@\n", "\n" + toml_nav(sections) + "\n")
    if "--server" in sys.argv[3:]:
        for before, after in (('repo_url = "https://github.com/jvrpapa05/tracegale-firmware"', 'repo_url = "/"'),
                              ('repo_name = "tracegale-firmware"', 'repo_name = "Back to Tracegale"'),
                              ('repo = "fontawesome/brands/github"', 'repo = "lucide/arrow-left"')):
            if config.count(before) != 1:
                raise SystemExit(f"zensical.toml no longer has: {before}")
            config = config.replace(before, after)
        # They install a server, so the public site gives them, always the newest.
        for installer in (out / "docs").glob("install.*"):
            installer.unlink()
    (out / "zensical.toml").write_text(config)
    print(f"Assembled the site's sources in {out}")


if __name__ == "__main__":
    main()
