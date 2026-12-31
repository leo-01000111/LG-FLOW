"""Writes the pages of the lab tutorials from docs/tutorials.

Usage: python site/make_tutorials.py [folder with the .md files]
The frame of each page is that of site/docs.html. The Site workflow passes the files of the newest
release, so the pages describe what people download.
"""
import re
import sys
from pathlib import Path

from make_docs import REPO, SITE, rich, table

# File, page, title on the page, what the search engines show, name and description of the picture.
PAGES = [
    ("step", "step.html", "Mind the step",
     "Water flows over a step in a channel. Find out how far behind it the flow comes back.",
     "tut-step", "The channel after the run, with the water turning back behind the step"),
    ("fan", "fan.html", "Eleven blades and a snail shell",
     "Draw a radial fan from nothing in the sketch editor and measure how much air it moves.",
     "tut-fan", "The fan after the run: fast air around the turning blades, leaving through the outlet"),
    ("expansion", "expansion.html", "The pipe gets fat",
     "Turbulent water in a pipe that suddenly widens, compared with measurements.",
     "tut-expansion", "Half of the pipe after the run, with slow water behind the edge"),
    ("delta_wing", "delta-wing.html", "Paper plane, fan included",
     "Half a delta wing in a wind tunnel in 3D, with a fan across its middle.",
     "case-delta", "Speed around the tilted wing from the side, with the fast jet of the fan under its rear half"),
    ("nozzle", "nozzle.html", "Faster than its own noise",
     "Air flows through a round nozzle, passes the speed of sound and slows down suddenly at a shock.",
     "tut-nozzle", "Mach number in half of the nozzle, dropping suddenly at the shock behind the throat"),
]


def fix_links(text):
    """Links between the files, which are relative to docs/tutorials, to the site or GitHub."""
    text = re.sub(r"\]\(\.\./\.\./README\.md#[^)]*\)", "](accuracy.html)", text)
    return re.sub(r"\]\(\.\./\.\./([^)]+)\)", rf"]({REPO}\1)", text)


def link_pages(html):
    """rich() sends relative links to GitHub; the accuracy page is here."""
    return html.replace(f'"{REPO}accuracy.html"', '"accuracy.html"')


def blocks(lines):
    """Paragraphs, tables and lists; what is indented under a list item belongs to it."""
    out, i = [], 0
    while i < len(lines):
        line = lines[i]
        if not line.strip():
            i += 1
        elif line.startswith("|"):
            end = i
            while end < len(lines) and lines[end].startswith("|"):
                end += 1
            out.append(table(lines[i:end], "numbers"))
            i = end
        elif mark := re.match(r"(\d+\.|-) +", line):
            tag = "ul" if mark[1] == "-" else "ol"
            items = []
            while i < len(lines) and (mark := re.match(r"(\d+\.|-) +", lines[i])):
                indent, item = len(mark[0]), [lines[i][len(mark[0]):]]
                i += 1
                while i < len(lines) and (lines[i].startswith(" " * indent) or (
                        not lines[i].strip() and i + 1 < len(lines)
                        and lines[i + 1].startswith(" " * indent))):
                    item.append(lines[i][indent:])
                    i += 1
                items.append("<li>" + blocks(item).removeprefix("<p>").replace("</p>", "", 1)
                             + "</li>" if not any(not s.strip() for s in item)
                             else "<li>" + blocks(item) + "</li>")
                while i < len(lines) and not lines[i].strip():
                    i += 1
            out.append(f"<{tag}>{''.join(items)}</{tag}>")
        else:
            end = i
            while end < len(lines) and lines[end].strip() and not re.match(
                    r"\||(\d+\.|-) +", lines[end]):
                end += 1
            out.append(f"<p>{rich(' '.join(' '.join(lines[i:end]).split()))}</p>")
            i = end
    return "\n".join(out)


def page(frame, text, name, title, about, picture, alt):
    text = fix_links(text)
    split = re.split(r"^## (.+)\n", re.sub(r"\A# .+\n", "", text), flags=re.M)
    head = link_pages(blocks(split[0].strip().splitlines()))
    # The app has a picture for each theme, a result only for each colour set.
    shot = (f'data-pal="{picture}" src="assets/{picture}-cool.webp" width="1600" height="800"'
            if picture.startswith("case-") else
            f'data-look="{picture}" src="assets/{picture}-cool-light.webp" width="1440" height="900"')
    html = [f'<section>\n<div class="head"><h1>{title}</h1>\n<div>{head}</div></div>\n'
            f'<div class="shot"><img {shot} alt="{alt}"></div>\n</section>']
    for heading, part in zip(split[1::2], split[2::2]):
        anchor = re.sub(r"[^a-z0-9]+", "-", heading.lower()).strip("-")
        html.append(f'<section class="ref" id="{anchor}">\n<h2>{rich(heading)}</h2>\n'
                    f"{link_pages(blocks(part.splitlines()))}\n</section>")
    html = "\n".join(html).replace(f'"{REPO}#', '"#')
    out = re.sub(r"(<main[^>]*>).*(</main>)", lambda m: f"{m[1]}\n{html}\n{m[2]}", frame, flags=re.S)
    out = re.sub(r"<title>.*?</title>", f"<title>{title}: LG-Flow</title>", out)
    out = re.sub(r'(<meta (?:name="description"|property="og:description") content=")[^"]*',
                 lambda m: m[1] + about, out)
    out = re.sub(r'(<meta property="og:title" content=")[^"]*', lambda m: m[1] + title, out)
    return out.replace("/docs.html\"", f"/{name}\"")


def main():
    folder = Path(sys.argv[1]) if len(sys.argv) > 1 else SITE.parent / "docs/tutorials"
    frame = (SITE / "docs.html").read_text(encoding="utf-8")
    for source, name, title, about, picture, alt in PAGES:
        text = (folder / f"{source}.md").read_text(encoding="utf-8")
        (SITE / name).write_text(page(frame, text, name, title, about, picture, alt),
                                 encoding="utf-8", newline="\n")
        print(name)


if __name__ == "__main__":
    main()
