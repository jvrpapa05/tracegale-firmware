#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""Turns the guides' plain Markdown into the docs site's components. The same files are read on GitHub and, for the Help
guides, in the web view, so they use only what those show well, and this makes the rest for the site:

- a list whose steps are parted by code, pictures or notes becomes one list, which keeps its numbers;
- "> [!WARNING]" and GitHub's other alerts become coloured notes, titled by a bold start that ends in . : ! or ?;
- <details> with a <summary> becomes a part that folds away;
- "<!-- tabs -->", then "#### Label" headings, then "<!-- /tabs -->" becomes tabs;
- "- [ ]" items stay checklists, and a picture on its own line becomes a figure with its caption;
- "Next: [page](link)" becomes a button;
- "<!-- icon: ... -->" and "<!-- summary: ... -->" after a heading become the page's icon and description.

A code block without a language, or a marker that isn't closed, stops the build.
"""
import re

FENCE = re.compile(r"^(```+)(.*)$")
ITEM = re.compile(r"^([-*]|\d+\.)( +)(?=\S)")
PICTURE = re.compile(r"^!\[([^\]]*)\]\(([^)\s]+)\)$")
ALERT = re.compile(r"^\[!(NOTE|TIP|IMPORTANT|WARNING|CAUTION|SUMMARY)\]$")
META = re.compile(r"^<!-- (icon|summary): (.*?) -->$")
NEXT = re.compile(r"^Next: \[([^\]]+)\]\(([^)]+)\)\.?$")
KINDS = {"NOTE": "note", "TIP": "tip", "IMPORTANT": "info", "WARNING": "warning", "CAUTION": "danger",
         "SUMMARY": "abstract"}  # docs_site.py makes the last one, for a report's headline
PAD = "    "


def spaces(line):
    return len(line) - len(line.lstrip(" "))


def indent(lines):
    return [PAD + line if line.strip() else "" for line in lines]


def starts_block(line):
    """Whether a line ends the paragraph before it."""
    return (not line.strip() or FENCE.match(line) or line.startswith(("#", ">", "|", "<details", "<!--", "- ", "* ", "1. "))
            or PICTURE.match(line))


class Page:
    def __init__(self, name):
        self.name = name

    def fail(self, why):
        raise SystemExit(f"{self.name}: {why}")

    def until(self, lines, i, end, what):
        """The index of the line that is `end`, outside code."""
        fence = False
        for j in range(i, len(lines)):
            if FENCE.match(lines[j].strip()):
                fence = not fence
            elif not fence and lines[j].strip() == end:
                return j
        return self.fail(f"{what} isn't closed with {end}")

    def blocks(self, lines):
        """Splits lines into (kind, rendered lines, source) blocks; the source of a list item is its marker."""
        out, i = [], 0
        while i < len(lines):
            line = lines[i]
            if not line.strip():
                i += 1
            elif m := FENCE.match(line):
                if not m.group(2).strip():
                    self.fail(f"a code block has no language: {lines[i + 1].strip()[:60]!r}")
                j = next((j for j in range(i + 1, len(lines)) if lines[j].strip() == m.group(1)), None)
                if j is None:
                    self.fail("a code block isn't closed")
                out.append(("code", lines[i:j + 1], None))
                i = j + 1
            elif line.startswith("> ") or line == ">":
                j = i
                while j < len(lines) and lines[j].startswith(">"):
                    j += 1
                out.append(("note", self.note([x[2:] for x in lines[i:j]]), None))
                i = j
            elif line.strip() == "<details>":
                j = self.until(lines, i, "</details>", "<details>")
                title = re.match(r"^<summary>(.*)</summary>$", lines[i + 1].strip())
                if not title:
                    self.fail("<details> isn't followed by a one-line <summary>")
                kind = "question" if title.group(1).endswith("?") else "info"
                out.append(("note", [f'??? {kind} "{self.title(title.group(1))}"', ""] + indent(self.render(lines[i + 2:j])), None))
                i = j + 1
            elif line.strip() == "<!-- tabs -->":
                j = self.until(lines, i, "<!-- /tabs -->", "<!-- tabs -->")
                out.append(("tabs", self.tabs(lines[i + 1:j]), None))
                i = j + 1
            elif m := PICTURE.match(line):
                caption, target = m.groups()
                out.append(("picture", ['<figure markdown="span">', f"  ![{caption}]({target}){{ loading=lazy }}",
                                        f"  <figcaption markdown=\"span\">{caption}</figcaption>", "</figure>"], None))
                i += 1
            elif m := NEXT.match(line):
                out.append(("text", [f"[Next: {m.group(1)}]({m.group(2)}){{ .md-button .md-button--primary }}"], None))
                i += 1
            elif m := ITEM.match(line):
                width, j, fence = m.end(), i + 1, False
                while j < len(lines):
                    inner = lines[j]
                    if FENCE.match(inner.strip()) and (fence or spaces(inner) >= 2):
                        fence = not fence
                    elif not fence and inner.strip() and spaces(inner) < 2:
                        break
                    j += 1
                body = lines[i + 1:j]
                cut = min([spaces(x) for x in body if x.strip()] or [width])
                inner = self.render([line[width:]] + [x[cut:] for x in body])
                marker = m.group(1) if m.group(1)[-1] == "." else "-"
                out.append(("item", inner, marker))
                i = j
            elif line.startswith(("#", "|")):
                j = i + 1
                while line.startswith("|") and j < len(lines) and lines[j].startswith("|"):
                    j += 1
                if line.startswith("|") and (j < i + 2 or not re.match(r"^\|[\s:|-]+$", lines[i + 1])):
                    self.fail(f"a row is cut off from its table: {line[:60]!r}")
                out.append(("heading" if line.startswith("#") else "table", lines[i:j], None))
                i = j
            else:
                j = i + 1
                while j < len(lines) and not starts_block(lines[j]):
                    j += 1
                out.append(("text", lines[i:j], None))
                i = j
        return out

    def title(self, text):
        return text.replace('"', "&quot;")

    def note(self, lines):
        kind = "note"
        if m := ALERT.match(lines[0].strip()):
            kind, lines = KINDS[m.group(1)], lines[1:]
        text = "\n".join(lines).strip()
        head = f"!!! {kind}"
        if m := re.match(r"\*\*([^*]+)[.:]\*\*\s*|\*\*([^*]+[!?])\*\*\s*", text):
            title = m.group(1) or m.group(2)
            if title.startswith("It worked if"):
                head = "!!! success"
            head += f' "{self.title(title)}"'
            text = text[m.end():]
            text = text[:1].upper() + text[1:]
        return [head, ""] + indent(self.render(text.splitlines()))

    def tabs(self, lines):
        out, label, body, fence = [], None, [], False

        def close():
            if label is not None:
                out.extend([f'=== "{self.title(label)}"', ""] + indent(self.render(body)) + [""])
            elif any(x.strip() for x in body):
                self.fail("text before the first #### heading in tabs")
        for line in lines:
            if FENCE.match(line.strip()):
                fence = not fence
            if not fence and line.startswith("#### "):
                close()
                label, body = line[5:].strip(), []
            else:
                body.append(line)
        close()
        return out[:-1]

    def render(self, lines):
        blocks = self.join_steps(self.blocks(lines))
        out = []
        for n, (kind, body, marker) in enumerate(blocks):
            if kind == "item":
                # A short item follows the one before closely; one that holds more stands apart.
                previous = blocks[n - 1] if n else None
                tight = previous and previous[0] == "item" and "" not in body and "" not in previous[1]
                if out and not tight:
                    out.append("")
                out.append(marker.ljust(4) + body[0])
                out.extend(indent(body[1:]))
                continue
            if out:
                out.append("")
            out.extend(body)
        return out

    def join_steps(self, blocks):
        """Puts code, pictures, notes and tabs that follow a numbered step into it, so the list, and its numbers, go on.
        A note goes in only if a further step follows; after the last step it's about the whole."""
        out, i = [], 0
        while i < len(blocks):
            kind, body, marker = blocks[i]
            i += 1
            if kind == "item" and marker != "-":
                j = i
                while j < len(blocks) and blocks[j][0] in ("code", "picture", "note", "tabs"):
                    j += 1
                goes_on = j < len(blocks) and blocks[j][0] == "item" and blocks[j][2] == f"{int(marker[:-1]) + 1}."
                body = list(body)
                while i < j and (goes_on or blocks[i][0] in ("code", "picture")):
                    body += [""] + blocks[i][1]
                    i += 1
            out.append((kind, body, marker))
        return out


def meta(text):
    """Takes the icon and summary markers out of a page's text."""
    found, kept = {}, []
    for line in text.splitlines():
        if m := META.match(line.strip()):
            found.setdefault(m.group(1), m.group(2))
        else:
            kept.append(line)
    return found, "\n".join(kept)


def enrich(name, text, icon=None):
    """A page's text for the site, and what its markers said."""
    found, text = meta(text)
    found.setdefault("icon", icon)
    body = "\n".join(Page(name).render(text.splitlines()))
    front = [f"icon: {found['icon']}"] if found["icon"] else []
    if found.get("summary"):
        front.append('description: "' + found["summary"].replace("`", "").replace('"', "'") + '"')
    if front:
        body = "---\n" + "\n".join(front) + "\n---\n\n" + body
    return body + "\n", found
