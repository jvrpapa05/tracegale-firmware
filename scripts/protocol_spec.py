#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 PHITES Embedded Research and Development on Engineering
# SPDX-License-Identifier: Apache-2.0
"""Keeps the device protocol's specification, docs/protocol/specification.md, true to the protocol, and renders it for print.

The specification's examples are generated from the test vectors (docs/protocol/vectors.json), and its tables of fields, error
codes, outcomes and other numbers are checked against the wire tool's (tools/wire/tracegale_wire.py), which the firmware's and
the server's tests hold to the same vectors. So the document can't drift from what devices and the server do.

Usage: protocol_spec.py --check            Fail if anything in the specification disagrees, or an example is out of date.
       protocol_spec.py --update           Regenerate the examples in place, then check.
       protocol_spec.py --html <file>      Write the specification as one HTML page laid out for print, for the PDF.
                                           Needs Python-Markdown, as in the docs site's environment.

Only --html needs anything beyond the standard library.
"""
import html
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SPEC = ROOT / "docs/protocol/specification.md"
VECTORS = ROOT / "docs/protocol/vectors.json"
sys.path.insert(0, str(ROOT / "tools/wire"))
import tracegale_wire as wire  # noqa: E402

RESET_REASONS = {0: "unknown", 1: "power on", 2: "reset pin", 3: "software", 4: "watchdog", 5: "brownout", 6: "debugger",
                 7: "CPU lockup", 8: "wake from low power"}
RECORD_ITEMS = ["seq", "uptime_ms", "level", "module", "text"]

# Tables in the specification that list a registry of numbers, marked by a comment before them, and what they must hold.
REGISTRIES = {
    "types": wire.TYPES, "errors": wire.ERRORS, "outcomes": wire.OUTCOMES, "system-metrics": wire.SYSTEM_METRICS,
    "levels": wire.LEVELS,
}

EXAMPLE = re.compile(r"<!-- example: (.+?) -->\n(.*?)<!-- /example -->", re.S)
HEADING = re.compile(r"^(#{2,4}) (?:(\d+(?:\.\d+)*) )?(.+)$")
CAPTION = re.compile(r"^\*(Table|Figure) (\d+): (.+)\*$")


def fail(errors):
    for error in errors:
        print(f"{SPEC.relative_to(ROOT)}: {error}", file=sys.stderr)
    sys.exit(1)


# ---- Examples: a vector's bytes, annotated item by item ---------------------------------------------------------------

# Colours: the envelope's parts, then one per field of the body, cycling. Light, with dark text, on the site's dark theme too.
ENVELOPE_COLOURS = {"start": "#d9d9d9", "version": "#c9daf8", "type": "#c9daf8", "id": "#c9daf8", "body": "#d9d9d9"}
FIELD_COLOURS = ["#fce5cd", "#d9ead3", "#fff2cc", "#ead1dc", "#d0e0e3", "#f4cccc", "#d9d2e9", "#cfe2f3"]
def annotate(data):
    """Explains one message, a row per part: (depth, field, key bytes, length bytes, value bytes, meaning, colour), and the
    colour of each byte. A field's key, its length (for text, bytes, lists and maps) and its value each have a column."""
    wire.decode(data)  # A vector that isn't valid has no place in an example.
    kind = wire.decode(data)[1]
    name = wire.TYPES[kind]
    fields = wire.FIELDS[name]
    byte_colour = [None] * len(data)
    rows = []

    def head(pos):
        first = data[pos]
        major, info = first >> 5, first & 0x1F
        size = 0 if info < 24 else 1 << (info - 24)
        value = info if info < 24 else int.from_bytes(data[pos + 1:pos + 1 + size], "big")
        return major, value, pos + 1 + size

    def shown(raw):
        return raw.hex(" ") if len(raw) <= 6 else raw[:4].hex(" ") + " … " + raw[-1:].hex()

    def paint(start, end, colour):
        for i in range(start, end):
            byte_colour[i] = colour

    def item(pos, depth, label, colour, key=b"", names=None, children=None):
        start = pos
        major, value, pos = head(pos)
        paint(start - len(key), pos, colour)
        head_bytes = data[start:pos]
        if major in (2, 3):
            raw = data[pos:pos + value]
            paint(pos, pos + value, colour)
            if major == 3:
                text = raw.decode()
                meaning = f'text, {value} characters: "{text if len(text) <= 28 else text[:27] + "…"}"'
            else:
                meaning = f"{value} bytes"
            rows.append((depth, label, key.hex(" "), head_bytes.hex(" "), shown(raw), meaning, colour))
            return pos + value
        if major in (4, 5):
            unit = ("items" if value != 1 else "item") if major == 4 else ("entries" if value != 1 else "entry")
            rows.append((depth, label, key.hex(" "), head_bytes.hex(" "), "",
                         f"{'list' if major == 4 else 'map'} of {value} {unit}, below", colour))
            for i in range(value):
                child_key = b""
                if major == 5:
                    key_start = pos
                    _, k, pos = head(pos)
                    child_key = data[key_start:pos]
                    child = children(k) if children else (f"{label}.{k}", None, None)
                else:
                    child = children(i) if children else (f"{label}[{i}]", None, None)
                pos = item(pos, depth + 1, child[0], colour, child_key, child[1], child[2])
            return pos
        if major == 0:
            meaning = f"{value}, {names[value]}" if names and value in names else f"number {value}"
        elif major == 1:
            meaning = f"number {-1 - value}"
        else:
            meaning = {20: "false", 21: "true", 22: "null"}[value]
        rows.append((depth, label, key.hex(" "), "", head_bytes.hex(" "), meaning, colour))
        return pos

    def field(key):
        label = fields.get(key, f"{key}, unknown")
        values = {("ERROR", 0): wire.ERRORS, ("IMG_RESULT", 1): wire.OUTCOMES, ("HELLO", 3): RESET_REASONS}
        if (name, key) in values:
            return label, values[(name, key)], None
        if name == "METRICS" and key == 1:
            return label, None, lambda k: (wire.SYSTEM_METRICS.get(k, str(k)), None, None)
        if name == "METRICS" and key in (2, 3):
            return label, None, lambda i: ("name" if i % 2 == 0 else "value", None, None)
        if name == "LOGS" and key == 2:
            return label, None, lambda i: (f"record {i}", None, lambda j: (RECORD_ITEMS[j], wire.LEVELS if j == 2 else None, None))
        return label, None, None

    pos = 0
    _, _, pos = head(0)
    paint(0, pos, ENVELOPE_COLOURS["start"])
    rows.append((0, "message", "", data[:pos].hex(" "), "", "list of 4 parts, below", ENVELOPE_COLOURS["start"]))
    for part, names in (("version", None), ("type", wire.TYPES), ("id", None)):
        pos = item(pos, 1, part, ENVELOPE_COLOURS[part], names=names)
    body_start = pos
    _, count, pos = head(pos)
    paint(body_start, pos, ENVELOPE_COLOURS["body"])
    rows.append((1, "body", "", data[body_start:pos].hex(" "), "", f"map of {count} fields, below", ENVELOPE_COLOURS["body"]))
    for n in range(count):
        key_start = pos
        _, key, pos = head(pos)
        label, names, children = field(key)
        pos = item(pos, 2, label, FIELD_COLOURS[n % len(FIELD_COLOURS)], data[key_start:pos], names, children)
    return rows, byte_colour


def example_markdown(data):
    """An example as the specification shows it: the bytes, coloured by field, then a table of the same parts in the same
    colours, with a column each for a field's key, length and value. It's HTML with its styles inline, so the docs site and
    the PDF draw it the same."""
    rows, colours = annotate(data)
    limit = 128
    dump = []
    for at in range(0, min(len(data), limit), 16):
        cells = " ".join(f'<span style="background:{colours[i]};color:#111">{data[i]:02x}</span>'
                         for i in range(at, min(at + 16, len(data), limit)))
        dump.append(f"{at:4d}  {cells}")
    more = f" The first {limit} are shown; the rest are in vectors.json." if len(data) > limit else ""
    cell = "border:1px solid #9aa5a8;padding:3px 7px;text-align:left;vertical-align:top"
    mono = "font-family:monospace;white-space:nowrap"
    out = ['<div class="example" style="break-inside:avoid;margin-top:12px">',
           f'<p style="margin:0 0 6px">{len(data)} bytes, coloured by field, offsets in decimal.{more}</p>',
           '<pre style="line-height:1.7;font-size:12px;margin:0 0 8px">' + "\n".join(dump) + "</pre>",
           '<table style="border-collapse:collapse;width:100%;font-size:12px;margin:0">',
           "<thead><tr>" + "".join(f'<th style="{cell};background:#e6ebe8;color:#111">{h}</th>'
                                   for h in ("Field", "Key", "Length", "Value bytes", "Means")) + "</tr></thead><tbody>"]
    for depth, label, key, length, value, meaning, colour in rows:
        indent = f"padding-left:{7 + 16 * depth}px"
        out.append(f'<tr style="background:{colour};color:#111">'
                   f'<td style="{cell};{indent};{mono}">{html.escape(label)}</td>'
                   f'<td style="{cell};{mono}">{key}</td><td style="{cell};{mono}">{length}</td>'
                   f'<td style="{cell};{mono}">{html.escape(value)}</td><td style="{cell}">{html.escape(meaning)}</td></tr>')
    out.append("</tbody></table>")
    out.append("</div>")
    return out


def vectors():
    return {v["name"]: v for v in json.loads(VECTORS.read_text())["valid"]}


def render_examples(text, errors):
    found = vectors()

    def fill(m):
        name = m.group(1)
        if name not in found:
            errors.append(f'example "{name}" isn\'t a valid vector in vectors.json')
            return m.group(0)
        body = "\n".join(example_markdown(bytes.fromhex(found[name]["hex"])))
        return f"<!-- example: {name} -->\n{body}\n<!-- /example -->"

    return EXAMPLE.sub(fill, text)


# ---- Checks -------------------------------------------------------------------------------------------------------

def lines_outside_fences(text):
    fence = False
    for number, line in enumerate(text.splitlines(), 1):
        if line.startswith("```"):
            fence = not fence
            continue
        if not fence:
            yield number, line


def headings(text):
    """(line, level, number or None, title) for every heading below the title."""
    out = []
    for number, line in lines_outside_fences(text):
        m = HEADING.match(line)
        if m:
            out.append((number, len(m.group(1)), m.group(2), m.group(3)))
    return out


def table_after(lines, start):
    """The rows of the first table at or after line index start, each a list of cells, without its header."""
    i = start
    while i < len(lines) and not lines[i].startswith("|"):
        if HEADING.match(lines[i]):
            return None
        i += 1
    rows = []
    while i < len(lines) and lines[i].startswith("|"):
        rows.append([c.strip() for c in lines[i].strip().strip("|").split("|")])
        i += 1
    return rows[2:] if len(rows) > 2 else None


def numbered_cells(rows, where, errors):
    """{number: name} from rows whose first cell is a number and second a `name`."""
    out = {}
    for row in rows:
        try:
            out[int(row[0])] = row[1].strip("`")
        except (ValueError, IndexError):
            errors.append(f"{where}: row {row} doesn't start with a number and a name")
    return out


def check(text):
    errors = []
    lines = text.splitlines()
    heads = headings(text)

    # Sections are numbered in order, so a reference like §4.1 means one thing.
    numbers = set()
    last = []
    for line, level, number, title in heads:
        if number is None:
            continue
        parts = [int(p) for p in number.split(".")]
        if len(parts) != level - 1:
            errors.append(f"line {line}: section {number} is at the wrong heading level")
        expected = (last[:len(parts) - 1] + [0])
        expected[-1] = (last[len(parts) - 1] if len(last) >= len(parts) else 0) + 1
        if parts != expected:
            errors.append(f"line {line}: section {number} should be {'.'.join(map(str, expected))}")
        last = parts
        numbers.add(number)
    for line, content in lines_outside_fences(text):
        for ref in re.findall(r"§(\d+(?:\.\d+)*)", content):
            if ref not in numbers:
                errors.append(f"line {line}: §{ref} names no section")

    # Tables and figures are numbered in order, each once.
    for kind in ("Table", "Figure"):
        seen = [int(m.group(2)) for _, l in lines_outside_fences(text) if (m := CAPTION.match(l)) and m.group(1) == kind]
        if seen != list(range(1, len(seen) + 1)):
            errors.append(f"{kind.lower()}s are numbered {seen}, not 1 to {len(seen)} in order")

    # Each message has its own section, whose first "Key" table lists exactly its fields, and an example.
    examples = {m.group(1) for m in EXAMPLE.finditer(text)}
    by_type = {}
    for name, v in vectors().items():
        by_type.setdefault(v["type"], set()).add(name)
    for kind, name in wire.TYPES.items():
        found = [(i, h) for i, h in enumerate(heads) if h[3] == name]
        if len(found) != 1:
            errors.append(f"{name} needs exactly one section titled {name}, has {len(found)}")
            continue
        index, (line, level, number, _) = found[0]
        end = next((h[0] for h in heads[index + 1:] if h[1] <= level), len(lines) + 1)
        section = lines[line:end - 1]
        start = next((i for i, l in enumerate(section) if l.startswith("| Key")), None)
        if start is None:
            errors.append(f"{name} (§{number}) has no table of fields starting \"| Key\"")
        else:
            rows = table_after(section, start) or []
            got = numbered_cells(rows, f"{name}'s fields", errors)
            if got != wire.FIELDS[name]:
                errors.append(f"{name}'s fields are {got}, but the wire tool has {wire.FIELDS[name]}")
        if not any(f"<!-- example: {e} -->" in "\n".join(section) for e in by_type.get(name, ())):
            errors.append(f"{name} (§{number}) has no example from vectors.json")
    for name in examples - set(vectors()):
        errors.append(f'example "{name}" isn\'t a valid vector')

    # Registries of numbers match the wire tool's.
    for i, line in enumerate(lines):
        m = re.match(r"<!-- registry: (.+) -->", line)
        if not m:
            continue
        if m.group(1) not in REGISTRIES:
            errors.append(f"line {i + 1}: no registry called {m.group(1)}")
            continue
        got = numbered_cells(table_after(lines, i + 1) or [], f"registry {m.group(1)}", errors)
        if got != REGISTRIES[m.group(1)]:
            errors.append(f"registry {m.group(1)} has {got}, but the wire tool has {REGISTRIES[m.group(1)]}")
    for name in REGISTRIES:
        if f"<!-- registry: {name} -->" not in text:
            errors.append(f"no table is marked <!-- registry: {name} -->")

    # Examples are as the vectors make them.
    regenerated = render_examples(text, errors)
    if regenerated != text:
        errors.append("an example is out of date: run scripts/protocol_spec.py --update")
    return errors


# ---- Diagrams: the Mermaid sequence diagrams the site draws, drawn here as SVG for print, which works offline ---------

def sequence_svg(source):
    """Draws a Mermaid sequenceDiagram: participants, A->>B and A-->>B messages, notes over one or two participants, and
    opt, loop and alt/else frames, which is all the specification uses. Anything else is an error, not a silent gap."""
    names, order, events = {}, [], []
    for raw in source.strip().splitlines()[1:]:
        line = raw.strip()
        if m := re.fullmatch(r"participant (\w+) as (.+)", line):
            names[m.group(1)] = m.group(2)
            order.append(m.group(1))
        elif m := re.fullmatch(r"(\w+)(--?)>>(\w+): (.+)", line):
            events.append(("msg", m.group(1), m.group(3), m.group(4), m.group(2) == "--"))
        elif m := re.fullmatch(r"Note over (\w+)(?:,(\w+))?: (.+)", line):
            events.append(("note", m.group(1), m.group(2) or m.group(1), m.group(3)))
        elif m := re.fullmatch(r"(opt|loop|alt) (.+)", line):
            events.append(("start", m.group(1), m.group(2)))
        elif m := re.fullmatch(r"else (.+)", line):
            events.append(("else", m.group(1)))
        elif line == "end":
            events.append(("end",))
        elif line:
            raise SystemExit(f"a diagram line this renderer doesn't draw: {line}")
    width, top = 680, 44
    x = {p: 90 + i * (width - 180) / max(1, len(order) - 1) for i, p in enumerate(order)}
    esc = html.escape
    out, frames, y = [], [], top + 22

    def text_width(t):
        return len(t) * 6.1

    for event in events:
        if event[0] == "msg":
            _, a, b, label, dashed = event
            mid = (x[a] + x[b]) / 2
            out.append(f'<text x="{mid}" y="{y}" text-anchor="middle">{esc(label)}</text>')
            dash = ' stroke-dasharray="5 3"' if dashed else ""
            out.append(f'<line x1="{x[a]}" y1="{y + 7}" x2="{x[b]}" y2="{y + 7}" class="arrow"{dash} marker-end="url(#head)"/>')
            y += 32
        elif event[0] == "note":
            _, a, b, label = event
            mid = (x[a] + x[b]) / 2
            w = max(text_width(label) + 18, abs(x[b] - x[a]) + 60)
            left = min(max(4, mid - w / 2), width - 4 - w)
            out.append(f'<rect x="{left}" y="{y - 13}" width="{w}" height="21" class="note"/>')
            out.append(f'<text x="{left + w / 2}" y="{y + 1}" text-anchor="middle">{esc(label)}</text>')
            y += 30
        elif event[0] == "start":
            depth = len(frames)
            frames.append((y - 4, depth))
            kind, label = event[1], event[2]
            out.append(f'<text x="{24 + 8 * depth}" y="{y + 9}" class="frame-label"><tspan class="kind">{kind}</tspan> '
                       f"[{esc(label)}]</text>")
            y += 30
        elif event[0] == "else":
            depth = len(frames) - 1
            out.append(f'<line x1="{16 + 8 * depth}" y1="{y - 6}" x2="{width - 16 - 8 * depth}" y2="{y - 6}" class="frame"'
                       ' stroke-dasharray="4 3"/>')
            out.append(f'<text x="{24 + 8 * depth}" y="{y + 9}" class="frame-label">[{esc(event[1])}]</text>')
            y += 30
        else:
            start, depth = frames.pop()
            out.append(f'<rect x="{16 + 8 * depth}" y="{start}" width="{width - 32 - 16 * depth}" height="{y - start - 8}"'
                       ' class="frame"/>')
            y += 6
    height = y + 4
    heads = []
    for p in order:
        w = text_width(names[p]) + 24
        heads.append(f'<rect x="{x[p] - w / 2}" y="6" width="{w}" height="26" class="actor"/>'
                     f'<text x="{x[p]}" y="23" text-anchor="middle" class="actor-label">{esc(names[p])}</text>'
                     f'<line x1="{x[p]}" y1="32" x2="{x[p]}" y2="{height - 4}" class="life"/>')
    style = ("text{font:11px \"Liberation Sans\",Arial,sans-serif;fill:#111}.arrow{stroke:#111;stroke-width:1.1}"
             ".life{stroke:#8a9799;stroke-width:1;stroke-dasharray:3 3}.actor{fill:#e6ebe8;stroke:#182f36}"
             ".actor-label{font-weight:bold}.note{fill:#f7f3d6;stroke:#b8a95a}.frame{fill:none;stroke:#5f6f72}"
             ".frame-label{font-size:10px}.kind{font-weight:bold}")
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {width} {height}" class="sequence"><style>{style}</style>'
            '<defs><marker id="head" markerWidth="9" markerHeight="7" refX="8" refY="3.5" orient="auto">'
            '<path d="M0,0 L9,3.5 L0,7 z" fill="#111"/></marker></defs>' + "".join(heads) + "".join(out) + "</svg>")


# ---- Print ---------------------------------------------------------------------------------------------------------

STYLE = """
@page { size: A4; margin: 22mm 20mm 20mm 20mm;
  @bottom-left { content: "Tracegale Device Protocol 1 · Specification, revision %(revision)s"; font: 8pt %(sans)s; color: #555; }
  @bottom-right { content: "Page " counter(page) " of " counter(pages); font: 8pt %(sans)s; color: #555; } }
@page :first { @bottom-left { content: none; } @bottom-right { content: none; } }
html { font: 10pt/1.45 %(sans)s; color: #111; }
body { margin: 0; }
h1, h2, h3, h4 { font-family: %(sans)s; line-height: 1.25; break-after: avoid; }
h2 { font-size: 16pt; break-before: page; margin: 0 0 10pt; padding-bottom: 4pt; border-bottom: 1.5pt solid #182f36; }
h3 { font-size: 12.5pt; margin: 16pt 0 6pt; }
h4 { font-size: 10.5pt; margin: 12pt 0 4pt; }
p, li { orphans: 3; widows: 3; }
table { border-collapse: collapse; width: 100%%; margin: 6pt 0 2pt; font-size: 9pt; break-inside: auto; }
tr { break-inside: avoid; }
th, td { border: 0.6pt solid #9aa5a8; padding: 3pt 5pt; text-align: left; vertical-align: top; }
th { background: #e6ebe8; }
code { font: 8.6pt %(mono)s; }
pre { font: 7.6pt/1.35 %(mono)s; background: #f4f4f0; border: 0.6pt solid #c9cfcc; padding: 6pt 8pt; white-space: pre;
  overflow: hidden; break-inside: avoid; }
pre code { font: inherit; }
figure { margin: 8pt 0 0; break-inside: avoid; }
figure svg { width: 100%%; height: auto; }
.cover thead { display: none; }
p.caption { font-size: 8.6pt; font-style: italic; text-align: center; margin: 2pt 0 10pt; }
a { color: inherit; text-decoration: none; }
.cover { height: 247mm; display: flex; flex-direction: column; justify-content: center; break-after: page; }
.cover h1 { font-size: 30pt; margin: 0 0 4pt; }
.cover .subtitle { font-size: 15pt; margin: 0 0 28pt; color: #333; }
.cover table { width: 60%%; font-size: 10pt; }
.cover td:first-child { width: 35%%; font-weight: bold; }
.toc { break-after: page; }
.toc h2 { break-before: avoid; }
.toc ol { list-style: none; padding: 0; margin: 0; }
.toc li { display: flex; gap: 6pt; margin: 1.5pt 0; }
.toc li .n { min-width: 34pt; }
.toc li.l2 { font-weight: bold; margin-top: 5pt; }
.toc li.l3 { padding-left: 14pt; }
.toc li .t { flex: 1; }
.toc h3 { break-before: avoid; }
"""


def to_html(text):
    import markdown  # Only here, so --check needs nothing beyond the standard library.

    revision = re.search(r"\| \*\*Revision\*\* \| ([^|]+) \|", text).group(1).strip()
    title, _, rest = text.partition("\n## ")
    rest = "## " + rest
    anchor = lambda number: "s-" + number.replace(".", "-")  # noqa: E731

    # Headings get anchors, so the contents and every § reference link to them.
    def head(m):
        level, number, title = m.group(1), m.group(2), m.group(3)
        ident = anchor(number) if number else re.sub(r"[^a-z0-9]+", "-", title.lower()).strip("-")
        return f"{level} {number + ' ' if number else ''}{title} {{#{ident}}}"

    rest = re.sub(r"```mermaid\n(.*?)```", lambda m: "\n<figure>" + sequence_svg(m.group(1)) + "</figure>\n", rest, flags=re.S)
    body, fence = [], False
    for line in rest.splitlines():
        if line.startswith("```"):
            fence = not fence
        if not fence and not line.startswith("<figure>"):
            if m := HEADING.match(line):
                line = head(m)
            elif m := CAPTION.match(line):
                ident = f"{m.group(1).lower()}-{m.group(2)}"
                line = f'<p class="caption" id="{ident}">{m.group(1)} {m.group(2)}: {html.escape(m.group(3))}</p>'
            line = re.sub(r"§(\d+(?:\.\d+)*)", lambda r: f"[§{r.group(1)}](#{anchor(r.group(1))})", line)
        body.append(line)
    md = markdown.Markdown(extensions=["tables", "fenced_code", "attr_list"])
    content = md.convert("\n".join(body))

    # The contents, and lists of tables and figures, from the headings and captions.
    toc = ['<nav class="toc"><h2 id="contents">Contents</h2><ol>']
    for _, level, number, name in headings(rest):
        if level > 3:
            continue
        ident = anchor(number) if number else re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-")
        toc.append(f'<li class="l{level}"><span class="n">{number or ""}</span><span class="t"><a href="#{ident}">'
                   f"{html.escape(name)}</a></span></li>")
    toc.append("</ol>")
    for kind in ("Table", "Figure"):
        caps = [(m.group(2), m.group(3)) for _, l in lines_outside_fences(rest) if (m := CAPTION.match(l)) and m.group(1) == kind]
        toc.append(f"<h3>{kind}s</h3><ol>")
        toc += [f'<li class="l3"><span class="t"><a href="#{kind.lower()}-{n}">{kind} {n}: {html.escape(c)}</a></span></li>'
                for n, c in caps]
        toc.append("</ol>")
    toc.append("</nav>")

    # The cover: the title, then the table of facts under it.
    cover_md = markdown.Markdown(extensions=["tables"])
    head_lines = title.strip().splitlines()
    name = head_lines[0].lstrip("# ").strip()
    cover = (f'<section class="cover"><h1>{html.escape(name)}</h1><p class="subtitle">Specification</p>'
             f"{cover_md.convert(chr(10).join(head_lines[1:]))}</section>")
    fonts = {"sans": '"Liberation Sans", Arial, "DejaVu Sans", sans-serif',
             "mono": '"Liberation Mono", "DejaVu Sans Mono", monospace', "revision": revision}
    return (f'<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><title>{html.escape(name)}</title>'
            f"<style>{STYLE % fonts}</style></head><body>{cover}{''.join(toc)}{content}</body></html>")


PDF_NAME = "tracegale-device-protocol-1.pdf"


def site_markdown(text):
    """The specification as a docs site page: numbered headings keep anchors that don't depend on their titles, every §
    reference links to its section, and the PDF is offered at the top."""
    out, fence = [], False
    for line in text.splitlines():
        if line.startswith("```"):
            fence = not fence
        if not fence:
            if (m := HEADING.match(line)) and m.group(2):
                line = f"{line} {{#s-{m.group(2).replace('.', '-')}}}"
            line = re.sub(r"§(\d+(?:\.\d+)*)", lambda r: f"[§{r.group(1)}](#s-{r.group(1).replace('.', '-')})", line)
        out.append(line)
        if line.startswith("# ") and not fence:
            out += ["", f"**Download:** [this specification as a PDF]({PDF_NAME}), for print or to keep a fixed copy."]
    return "\n".join(out) + "\n"


def main(args):
    text = SPEC.read_text()
    if args == ["--update"]:
        errors = []
        updated = render_examples(text, errors)
        if errors:
            fail(errors)
        if updated != text:
            SPEC.write_text(updated)
            text = updated
            print("Examples regenerated from vectors.json.")
        args = ["--check"]
    if args == ["--check"]:
        errors = check(text)
        if errors:
            fail(errors)
        print("The protocol specification agrees with the wire tool and the test vectors.")
        return 0
    if len(args) == 2 and args[0] == "--html":
        errors = check(text)
        if errors:
            fail(errors)
        Path(args[1]).write_text(to_html(text))
        return 0
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
