"""Writes the settings and accuracy pages from the README of a release.

Usage: python site/make_docs.py README.md
Replaces what is between the markers in site/settings.html and site/accuracy.html. The Site
workflow passes the README of the newest release, so the pages describe what people download.
"""
import re
import sys
from pathlib import Path

from make_changes import inline

SITE = Path(__file__).parent
REPO = "https://github.com/leo-01000111/LG-FLOW/blob/main/"

# Titles on the site for the headings of the README. A heading that is not here keeps its own.
SETTINGS = {
    "Mesh and solver (structured grid, `lgflow`)": "Plain boxes in 2D",
    "Output": "What it writes",
    "Boundary conditions": "What happens at the edges",
    "Unstructured solver (cases with `mesh.file`, a shape, heat or turbulence)":
        "Shapes, heat, turbulence and 3D",
}
ACCURACY = {
    "Re = 1000": "Box with a sliding lid, Re = 1000",
    "Cube with a moving lid, 3D": "Cube with a sliding lid, 3D",
}


def rich(text):
    """Like inline(), with bold text, italics and links into the repository."""
    text = re.sub(r"\]\((?!https?:|#)([^)\s]+)\)", rf"]({REPO}\1)", text)
    text = re.sub(r"\[([^\]]+)\]\(#[^)]*\)", r"\1", text)
    text = re.sub(r"\*\*([^*]+)\*\*", r"<strong>\1</strong>", inline(text))
    return re.sub(r"(?<![\w*])\*([^*\s][^*]*)\*(?![\w*])", r"<em>\1</em>", text)


def cells(line):
    return [c.replace(r"\|", "|").strip()
            for c in re.split(r"(?<!\\)\|", line.strip().strip("|"))]


def table(lines, kind):
    head = "".join(f'<th scope="col">{rich(c)}</th>' for c in cells(lines[0]))
    rows = []
    for line in lines[2:]:
        first, *rest = cells(line)
        rows.append(f'<tr><th scope="row">{rich(first)}</th>'
                    + "".join(f"<td>{rich(c)}</td>" for c in rest) + "</tr>")
    return (f'<div class="scroll"><table class="{kind}"><thead><tr>{head}</tr></thead>'
            f'<tbody>{"".join(rows)}</tbody></table></div>')


def body(text, kind):
    """Turns paragraphs, lists, tables, quotes and code blocks into HTML."""
    out = []
    for fence, block in re.findall(r"^```\w*\n(.*?)^```$|((?:^(?!```)[^\n]*\n?)+)", text,
                                   flags=re.M | re.S):
        if fence:
            code = fence.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
            out.append(f"<pre>{code.rstrip()}</pre>")
            continue
        for part in re.split(r"\n\s*\n", block.strip("\n")):
            lines = part.splitlines()
            if not part.strip() or part.startswith("CTest `"):  # how a test is run
                continue
            if lines[0].startswith("|"):
                out.append(table(lines, kind))
            elif lines[0].startswith("- "):
                items = re.split(r"^- ", part, flags=re.M)[1:]
                out.append("<ul>" + "".join(f"<li>{rich(' '.join(i.split()))}</li>"
                                            for i in items) + "</ul>")
            else:
                out.append(f"<p>{rich(' '.join(re.sub(r'^> ?', '', part, flags=re.M).split()))}</p>")
    return "\n".join(out)


def section(readme, title):
    """The text under a heading of level 2, or an error if it is gone."""
    found = re.search(rf"^## {re.escape(title)}\n(.*?)(?=^## |\Z)", readme, flags=re.M | re.S)
    if not found:
        raise SystemExit(f"no section '{title}' in the README")
    return found[1]


def parts(text):
    """Pairs of heading and text for the headings of level 3."""
    split = re.split(r"^### (.+)\n", text, flags=re.M)
    return list(zip(split[1::2], split[2::2]))


def write(name, pieces, titles, kind):
    html = []
    for heading, text in pieces:
        title = titles.get(heading, heading)
        anchor = re.sub(r"[^a-z0-9]+", "-", title.lower()).strip("-")
        html.append(f'<section class="ref" id="{anchor}">\n<h2>{rich(title)}</h2>\n'
                    f"{body(text, kind)}\n</section>")
    page = SITE / name
    old = page.read_text(encoding="utf-8")
    new, count = re.subn(r"(<!-- readme -->).*(<!-- /readme -->)",
                         lambda m: m[1] + "\n" + "\n".join(html) + "\n" + m[2], old, flags=re.S)
    if count != 1:
        raise SystemExit(f"{name} has no markers")
    page.write_text(new, encoding="utf-8", newline="\n")
    print(f"{name}: {len(html)} sections")


def main():
    readme = Path(sys.argv[1]).read_text(encoding="utf-8")
    write("settings.html", parts(section(readme, "Configuration reference")), SETTINGS, "keys")
    cavity = parts(section(readme, "Validation: lid-driven cavity at Re = 100 and Re = 1000"))
    tests = parts(section(readme, "Test suite"))
    write("accuracy.html", [p for p in cavity if p[0].startswith("Re =")] + tests, ACCURACY,
          "numbers")


if __name__ == "__main__":
    main()
