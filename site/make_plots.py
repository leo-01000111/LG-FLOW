"""Draws the velocity profiles of the cavity at Re = 1000 on site/accuracy.html.

Usage: python site/make_plots.py <centerline.csv of the Van Leer validation run>

The run comes from lgflow_validate_lid with case_validate_re1000_van_leer.cfg; the points are
those of Ghia et al. in cases/lid_driven_cavity. Replaces what is between the markers.
"""
import csv
import re
import sys
from pathlib import Path

SITE = Path(__file__).parent
GHIA = SITE.parent / "cases/lid_driven_cavity/ghia1982_re1000.csv"
WIDTH, HEIGHT = 520, 420
LEFT, RIGHT, TOP, BOTTOM = 58, 16, 16, 54


def read(path):
    rows = {"u": [], "v": []}
    with open(path, encoding="utf-8") as file:
        lines = [line for line in file if not line.startswith("#")]
    for axis, coord, value in list(csv.reader(lines))[1:]:
        rows[axis].append((float(coord), float(value)))
    return {axis: sorted(points) for axis, points in rows.items()}


def chart(ours, theirs, x_axis, y_axis, name):
    """@param x_axis, y_axis (title, first tick, last tick, step)."""
    def place(axis, low, high):
        first, last = axis[1], axis[2]
        return lambda value: low + (value - first) / (last - first) * (high - low)

    x, y = place(x_axis, LEFT, WIDTH - RIGHT), place(y_axis, HEIGHT - BOTTOM, TOP)

    def ticks(axis):
        return [axis[1] + k * axis[3] for k in range(round((axis[2] - axis[1]) / axis[3]) + 1)]

    def text(value):
        return f"{value + 0.0:.2g}".replace("-", "\u2212") if abs(value) > 1e-9 else "0"

    out = [f'<svg viewBox="0 0 {WIDTH} {HEIGHT}" role="img" aria-label="{name}">', '<g class="grid">']
    out += [f'<path d="M{x(t):.1f} {TOP}V{HEIGHT - BOTTOM}"/>' for t in ticks(x_axis)]
    out += [f'<path d="M{LEFT} {y(t):.1f}H{WIDTH - RIGHT}"/>' for t in ticks(y_axis)]
    out.append("</g>")
    # Phones show every second number.
    out += [f'<text x="{x(t):.1f}" y="{HEIGHT - BOTTOM + 20}" text-anchor="middle"'
            f'{" class=" + chr(34) + "thin" + chr(34) if k % 2 else ""}>{text(t)}</text>'
            for k, t in enumerate(ticks(x_axis))]
    out += [f'<text x="{LEFT - 8}" y="{y(t) + 5:.1f}" text-anchor="end">{text(t)}</text>'
            for t in ticks(y_axis)]
    out.append(f'<text x="{(LEFT + WIDTH - RIGHT) / 2}" y="{HEIGHT - 8}" text-anchor="middle">'
               f"{x_axis[0]}</text>")
    out.append(f'<text transform="translate(14 {(TOP + HEIGHT - BOTTOM) / 2}) rotate(-90)" '
               f'text-anchor="middle">{y_axis[0]}</text>')
    path = "L".join(f"{x(a):.1f} {y(b):.1f}" for a, b in ours)
    out.append(f'<path class="ours" d="M{path}"/>')
    for a, b in theirs:
        out.append(f'<g class="ghia"><title>Ghia et al.: {x_axis[0].split(",")[0]} {text(round(a, 4))}, '
                   f'{y_axis[0].split(",")[0]} {text(round(b, 4))}</title>'
                   f'<circle class="hit" cx="{x(a):.1f}" cy="{y(b):.1f}" r="12"/>'
                   f'<circle cx="{x(a):.1f}" cy="{y(b):.1f}" r="4.5"/></g>')
    out.append("</svg>")
    return "".join(out)


def main():
    ours, theirs = read(sys.argv[1]), read(GHIA)

    def swapped(points):
        return [(b, a) for a, b in points]

    down = chart(swapped(ours["u"]), swapped(theirs["u"]), ("Speed to the right, m/s", -0.4, 1.0, 0.2),
                 ("Height, m", 0.0, 1.0, 0.2), "Speed to the right on the vertical line through the middle")
    across = chart(ours["v"], theirs["v"], ("Distance from the left, m", 0.0, 1.0, 0.2),
                   ("Speed upwards, m/s", -0.6, 0.4, 0.2),
                   "Speed upwards on the horizontal line through the middle")
    html = f"""<section class="ref">
<h2>Two cuts through a box</h2>
<p>A cavity with a moving lid at Re = 1000, on 64 x 64 cells with the Van Leer scheme. The first plot runs from the floor to the lid, the second from wall to wall. Point at a dot for its value.</p>
<p class="keys"><span><i class="line"></i>LG-Flow</span> <span><i class="dot"></i>Ghia et al. (1982), 129 x 129</span></p>
<div class="plots">{down}{across}</div>
</section>"""
    page = SITE / "accuracy.html"
    new, count = re.subn(r"(<!-- plots -->).*(<!-- /plots -->)",
                         lambda m: f"{m[1]}\n{html}\n{m[2]}", page.read_text(encoding="utf-8"),
                         flags=re.S)
    if count != 1:
        raise SystemExit("accuracy.html has no markers")
    page.write_text(new, encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
