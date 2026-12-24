"""Draws lgflow.ico, the same mark as Style::logoIcon(). Needs Pillow."""
from pathlib import Path

from PIL import Image, ImageDraw

TILE, BARS, LINE = "#191e20", "#e9edec", "#ff6aa8"


def draw(size: int) -> Image.Image:
    big = Image.new("RGBA", (size * 8, size * 8))
    ImageDraw.Draw(big).rounded_rectangle((0, 0, size * 8 - 1, size * 8 - 1), size * 8 * 0.18, TILE)
    image = big.resize((size, size), Image.LANCZOS)
    pen, unit = ImageDraw.Draw(image), size / 16
    for k, width in enumerate((5, 9, 12, 9, 5)):
        x, y = round(2 * unit), int((2 + 2.5 * k) * unit + 0.5)
        w, h = round(width * unit), max(1, int(1.75 * unit + 0.5))
        pen.rectangle((x, y, x + w - 1, y + h - 1), LINE if k == 2 else BARS)
    return image


images = [draw(size) for size in (256, 128, 64, 48, 32, 24, 16)]
images[0].save(Path(__file__).with_name("lgflow.ico"), append_images=images[1:],
               sizes=[i.size for i in images])
