"""Writes the released versions of CHANGELOG.md into the patch notes page.

Usage: python site/make_changes.py
Replaces what is between the two markers in site/changes.html. The Site workflow runs it before
publishing, so the committed page holds only a link.
"""
import datetime
import html
import re
from pathlib import Path

SITE = Path(__file__).parent
RELEASES = "https://github.com/leo-01000111/LG-FLOW/releases/tag/v"


def inline(text):
    """Escapes a text and turns its code spans and links into HTML."""
    text = html.escape(text, quote=False)
    text = re.sub(r"`([^`]+)`", r"<code>\1</code>", text)
    return re.sub(r"\[([^\]]+)\]\((https?://[^)\s]+)\)", r'<a href="\2">\1</a>', text)


def body(text):
    """Turns the headings and lists of one version into HTML."""
    out, item = [], []

    def close():
        if item:
            out.append(f"<li>{inline(' '.join(item))}</li>")
            item.clear()

    in_list = False
    for line in text.splitlines():
        if line.startswith("### "):
            close()
            if in_list:
                out.append("</ul>")
                in_list = False
            out.append(f"<h3>{inline(line[4:])}</h3>")
        elif line.startswith("- "):
            close()
            if not in_list:
                out.append("<ul>")
                in_list = True
            item.append(line[2:])
        elif line.strip():
            if item:
                item.append(line.strip())
            else:
                out.append(f"<p>{inline(line.strip())}</p>")
    close()
    if in_list:
        out.append("</ul>")
    return "\n".join(out)


def main():
    changelog = (SITE.parent / "CHANGELOG.md").read_text(encoding="utf-8")
    parts = re.split(r"^## \[([\d.]+)\] - (\d{4}-\d{2}-\d{2})\n", changelog, flags=re.M)[1:]
    if not parts:
        raise SystemExit("no released version in CHANGELOG.md")
    versions = []
    for number, date, text in zip(parts[::3], parts[1::3], parts[2::3]):
        text = re.sub(r"^\[[^\]]+\]: .*$", "", text, flags=re.M)
        day = datetime.date.fromisoformat(date)
        versions.append(
            f'<section class="version" id="v{number}">\n<div class="head"><div><h2>'
            f'<a href="{RELEASES}{number}">{number}</a></h2>'
            f'<p><time datetime="{date}">{day.day} {day:%B %Y}</time></p></div>\n'
            f"<div>{body(text)}</div></div>\n</section>")
    page = SITE / "changes.html"
    old = page.read_text(encoding="utf-8")
    new, count = re.subn(r"(<!-- versions -->).*(<!-- /versions -->)",
                         lambda m: m[1] + "\n" + "\n".join(versions) + "\n" + m[2], old, flags=re.S)
    if count != 1:
        raise SystemExit("changes.html has no markers")
    page.write_text(new, encoding="utf-8", newline="\n")
    print(f"{len(versions)} versions")


if __name__ == "__main__":
    main()
