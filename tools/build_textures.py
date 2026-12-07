#!/usr/bin/env python3
"""Build the shipped Starlight screensaver textures with Pillow alone.

The ray-traced and procedural master art lives in ``tools/art``. The skin
repository's ``tools/render_cosmos.py --screensaver <this checkout>`` renders
it with NumPy. This builder only copies the masters, crops the parallax star
sprites and draws the clock glyphs, so every build is byte-identical.
"""

import argparse
import json
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / "tools/art"
MEDIA = Path("resources/skins/Default/media")
FROST = (244, 247, 251)
MASTERS = ("sky-deep.png", "sky-quiet.png", "nebula.png", "nebula-secondary.png",
           "horizon-base.png", "horizon-flow-a.png", "horizon-flow-b.png", "horizon-core.png",
           "horizon-front.png", "hotspot.png", "jet.png", "jet-b.png", "jet-lensed.png", "knot.png",
           "sun.png",
           "twinkle.png", "comet.png", "meteor.png", "planet.png")
MONTHS = ("JANUARY", "FEBRUARY", "MARCH", "APRIL", "MAY", "JUNE", "JULY",
          "AUGUST", "SEPTEMBER", "OCTOBER", "NOVEMBER", "DECEMBER")
# Clock geometry, shared with the window: glyph boxes meet at the colon centre.
DIGIT_BOX = (132, 120)
COLON_BOX = (28, 120)
DATE_BOX = (320, 40)
SUPER = 4


def font(size):
    face = ImageFont.truetype(str(ROOT / "tools/fonts/manrope.woff2"), size * SUPER)
    face.set_variation_by_axes([200])
    return face


def glyphs(text, box, size, alpha, align, tracking=0.0, weight=None):
    """Supersampled text, aligned to the box edge that meets the colon centre."""
    face = font(size)
    if weight:
        face.set_variation_by_axes([weight])
    canvas = Image.new("L", (box[0] * SUPER, box[1] * SUPER))
    draw = ImageDraw.Draw(canvas)
    widths = [draw.textlength(c, font=face) for c in text]
    total = sum(widths) + tracking * size * SUPER * (len(text) - 1)
    x = {"right": canvas.width - total, "left": 0, "centre": (canvas.width - total) / 2}[align]
    top, bottom = face.getbbox("0")[1], face.getbbox("0")[3]
    y = (canvas.height - (bottom - top)) / 2 - top
    for character, width in zip(text, widths):
        draw.text((x, y), character, font=face, fill=round(255 * alpha))
        x += width + tracking * size * SUPER
    mask = canvas.resize(box, Image.Resampling.LANCZOS)
    image = Image.new("RGBA", box, FROST + (0,))
    image.putalpha(mask)
    return image


def build(output):
    media = output / MEDIA
    images = {name: Image.open(ART / name) for name in MASTERS}
    near = Image.open(ART / "stars-near.png")
    for index, box in enumerate(json.loads((ART / "stars-near.json").read_text()), 1):
        images[f"stars-near/{index:02}.png"] = near.crop(tuple(box))
    for minute in range(60):
        images[f"clock/{minute:02}.png"] = glyphs(f"{minute:02}", DIGIT_BOX, 104, .34, "left")
    for hour in [f"{n:02}" for n in range(24)] + [str(n) for n in range(1, 10)]:
        images[f"clock/h{hour}.png"] = glyphs(hour, DIGIT_BOX, 104, .34, "right")
    images["clock/colon.png"] = glyphs(":", COLON_BOX, 104, .24, "centre")
    for number, name in enumerate(MONTHS, 1):
        images[f"date/m{number:02}.png"] = glyphs(name, DATE_BOX, 22, .26, "right", .34, 400)
    for day in range(1, 32):
        images[f"date/d{day}.png"] = glyphs(str(day), DATE_BOX, 22, .26, "left", .34, 400)
    for relative, image in images.items():
        path = media / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        image.save(path, compress_level=9)
    Image.open(ART / "icon.png").save(output / "icon.png", compress_level=9)
    Image.open(ART / "fanart.png").convert("RGB").save(output / "fanart.jpg", quality=95, subsampling=0)
    return len(images) + 2


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=ROOT, help="Package root for generated art")
    args = parser.parse_args()
    print(f"Rendered {build(args.output)} assets to {args.output}")
