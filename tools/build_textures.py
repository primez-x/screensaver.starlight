#!/usr/bin/env python3
"""Render deterministic Starlight art with Pillow. No runtime image library is required."""

import argparse
import math
from pathlib import Path
import random

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parents[1]
MEDIA = Path("resources/skins/Default/media")
VOID = (3, 5, 10, 255)
FROST = (244, 247, 251)
GOLD = (245, 194, 122)
WARM = (255, 246, 228)


def font(size):
    face = ImageFont.truetype(str(ROOT / "tools/fonts/manrope.woff2"), size)
    face.set_variation_by_axes([200])
    return face


def stars(count, seed, max_radius, avoid=False):
    """Use half-size layers with a 64-pixel logical overscan margin."""
    rng = random.Random(seed)
    high = Image.new("RGBA", (4096, 2304))
    draw = ImageDraw.Draw(high)
    for _ in range(count):
        x, y = rng.uniform(0, 2048), rng.uniform(0, 1152)
        if avoid and (x - 1404) ** 2 + (y - 366) ** 2 < 230 ** 2:
            continue
        r = rng.choice((0.6, 0.7, 0.8, 1, 1.2, max_radius))
        colour = FROST + (round(rng.uniform(0.25, 0.9) * 255),)
        draw.ellipse(((x-r)*2, (y-r)*2, (x+r)*2, (y+r)*2), fill=colour)
    return high.resize((1024, 576), Image.Resampling.LANCZOS)


def nebula():
    size = (768, 432)
    result = Image.new("RGBA", size)
    clouds = ((520, 420, 620, 260, -18, (58, 79, 138), 0.35),
              (1500, 820, 560, 220, 12, (122, 74, 138), 0.25),
              (1340, 330, 420, 300, 0, GOLD, 0.12))
    for cx, cy, rx, ry, angle, colour, strength in clouds:
        layer = Image.new("RGBA", size)
        pixels = layer.load()
        sine, cosine = math.sin(math.radians(angle)), math.cos(math.radians(angle))
        for y in range(size[1]):
            for x in range(size[0]):
                dx, dy = x * 2.5 - cx, y * 2.5 - cy
                distance = math.hypot((dx*cosine + dy*sine)/rx, (-dx*sine + dy*cosine)/ry)
                opacity = max(0, 1 - distance) * strength
                if opacity:
                    pixels[x, y] = colour + (round(255 * opacity),)
        result.alpha_composite(layer.filter(ImageFilter.GaussianBlur(16)))
    return result


def event_horizon(width=512, tilt=20):
    """Gold accretion disk, upper lens, photon ring, black core, near-side flare."""
    scale = 3
    height = round(width * 0.75)
    size = (width * scale, height * scale)
    cx, cy, radius = width * scale / 2, height * scale / 2, 70 * scale * width / 512
    result = Image.new("RGBA", size)

    def ellipse(rx, ry, colour, width, blur=0):
        layer = Image.new("RGBA", size)
        ImageDraw.Draw(layer).ellipse((cx-rx, cy-ry, cx+rx, cy+ry),
                                      outline=colour, width=max(1, round(width)))
        return layer.filter(ImageFilter.GaussianBlur(blur)) if blur else layer

    draw = ImageDraw.Draw(result)
    stops = ((0, 0), (0.42, 0), (0.5, 0.55), (0.62, 0.12), (1, 0))
    for step in range(240, 0, -1):
        fraction = step / 240
        for (a, low), (b, high) in zip(stops, stops[1:]):
            if a <= fraction <= b:
                opacity = low + (high-low)*(fraction-a)/(b-a)
                break
        extent = radius * 2.4 * fraction
        draw.ellipse((cx-extent, cy-extent, cx+extent, cy+extent),
                     fill=GOLD+(round(255*opacity),))
    disk = Image.new("RGBA", size)
    for stroke, colour, blur in ((0.36, GOLD + (65,), 6),
                                (0.14, GOLD + (215,), 2),
                                (0.03, WARM + (215,), 0)):
        disk.alpha_composite(ellipse(radius*2.6, radius*0.3, colour,
                                     radius*stroke, blur*scale))
    fade = Image.new("L", size)
    draw = ImageDraw.Draw(fade)
    for x in range(size[0]):
        edge = abs(x-cx) / (radius*2.75)
        draw.line((x, 0, x, size[1]), fill=round(255*max(0, min(1, (1-edge)*2.4))))
    disk.putalpha(ImageChops.multiply(disk.getchannel("A"), fade))
    back = disk.copy()
    ImageDraw.Draw(back).rectangle((0, cy, size[0], size[1]), fill=(0, 0, 0, 0))
    result.alpha_composite(back)
    for factor, start, end, stroke, colour, blur in (
            (1.42, 180, 360, 0.5, GOLD+(72,), 6),
            (1.42, 180, 360, 0.2, GOLD+(218,), 2),
            (1.42, 180, 360, 0.035, WARM+(218,), 0),
            (1.16, 0, 180, 0.09, GOLD+(153,), 2)):
        layer = Image.new("RGBA", size)
        extent = radius*factor
        ImageDraw.Draw(layer).arc((cx-extent, cy-extent, cx+extent, cy+extent),
                                  start, end, fill=colour, width=max(1, round(radius*stroke)))
        result.alpha_composite(layer.filter(ImageFilter.GaussianBlur(blur*scale)))
    result.alpha_composite(ellipse(radius*1.06, radius*1.06, WARM+(242,), radius*0.035, 2*scale))
    ImageDraw.Draw(result).ellipse((cx-radius, cy-radius, cx+radius, cy+radius), fill=(1, 2, 4, 255))
    front = disk.copy()
    ImageDraw.Draw(front).rectangle((0, 0, size[0], cy-1), fill=(0, 0, 0, 0))
    result.alpha_composite(front)
    flare = Image.new("RGBA", size)
    x, y, r = cx-radius*2.1, cy+radius*0.06, radius*0.1
    ImageDraw.Draw(flare).ellipse((x-r, y-r, x+r, y+r), fill=WARM+(220,))
    result.alpha_composite(flare.filter(ImageFilter.GaussianBlur(2*scale)))
    result = result.rotate(tilt, Image.Resampling.BICUBIC)
    return result.resize((width, height), Image.Resampling.LANCZOS)


def sparkle():
    high = Image.new("RGBA", (192, 192))
    draw = ImageDraw.Draw(high)
    points = ((96, 18), (107, 85), (174, 96), (107, 107),
              (96, 174), (85, 107), (18, 96), (85, 85))
    glow = Image.new("RGBA", high.size)
    ImageDraw.Draw(glow).ellipse((70, 70, 122, 122), fill=GOLD+(130,))
    high.alpha_composite(glow.filter(ImageFilter.GaussianBlur(12)))
    draw.polygon(points, fill=WARM+(240,))
    return high.resize((64, 64), Image.Resampling.LANCZOS)


def planet():
    result = Image.new("RGBA", (64, 64))
    pixels = result.load()
    for y in range(64):
        for x in range(64):
            dx, dy = (x-31.5)/29, (y-31.5)/29
            squared = dx*dx + dy*dy
            if squared <= 1:
                light = max(0, -dx*0.5 - dy*0.5 + math.sqrt(1-squared)*0.7)
                edge = max(0, 1-squared)**0.3
                pixels[x, y] = (round(11+148*light*edge), round(18+164*light*edge),
                                round(32+184*light*edge), 255)
    return result.resize((32, 32), Image.Resampling.LANCZOS)


def streak(comet=True):
    width, height = (640, 32) if comet else (192, 8)
    high = Image.new("RGBA", (width*2, height*2))
    draw = ImageDraw.Draw(high)
    head = (width-16)*2
    for x in range(round(head)):
        progress = x/head
        radius = max(0.6, (1-progress)*6) if comet else 0.7
        colour = tuple(round(a+(b-a)*progress) for a, b in zip((156, 196, 255), WARM))
        draw.line((x, height-radius, x, height+radius), fill=colour+(round(210*progress**1.4),))
    if comet:
        glow = Image.new("RGBA", high.size)
        ImageDraw.Draw(glow).ellipse((head-13, height-13, head+13, height+13), fill=GOLD+(190,))
        high.alpha_composite(glow.filter(ImageFilter.GaussianBlur(5)))
        ImageDraw.Draw(high).ellipse((head-5, height-5, head+5, height+5), fill=WARM+(255,))
    return high.resize((width, height), Image.Resampling.LANCZOS)


def build(output):
    media = output / MEDIA
    media.mkdir(parents=True, exist_ok=True)
    images = {
        "void.png": Image.new("RGBA", (1, 1), VOID),
        "stars-far.png": stars(260, 21, 0.8),
        "stars-mid.png": stars(120, 22, 1.3, True),
        "stars-near.png": stars(40, 23, 2.2, True),
        "stars-quiet.png": stars(220, 13, 1.6, True),
        "nebula.png": nebula(),
        "event-horizon.png": event_horizon(),
        "twinkle.png": sparkle(),
        "planet.png": planet(),
        "comet.png": streak(),
        "meteor.png": streak(False),
    }
    # Bake the haze and dense star layers into one opaque background per style.
    for style in ('deep', 'quiet'):
        field = Image.new('RGBA', (1024, 576), VOID)
        haze = images['nebula.png'].resize(field.size, Image.Resampling.LANCZOS)
        if style == 'quiet':
            haze.putalpha(haze.getchannel('A').point(lambda value: round(value * 0.6)))
        field.alpha_composite(haze)
        for name in (('stars-far.png', 'stars-mid.png') if style == 'deep' else ('stars-quiet.png',)):
            field.alpha_composite(images[name])
        images['field-' + style + '.png'] = field.convert('RGB')
    face = font(64)
    for value in [f"{n:02}" for n in range(60)] + [str(n) for n in range(1, 10)]:
        image = Image.new("RGBA", (80, 90))
        draw = ImageDraw.Draw(image)
        draw.text((78, 18), value, font=face, anchor="rt", fill=FROST+(89,))
        images[f"clock/{value}.png"] = image
    colon = Image.new("RGBA", (18, 90))
    ImageDraw.Draw(colon).text((9, 18), ":", font=face, anchor="mt", fill=FROST+(89,))
    images["clock/colon.png"] = colon
    background_sources = {"stars-far.png", "stars-mid.png", "stars-quiet.png", "nebula.png"}
    for relative, image in images.items():
        if relative in background_sources:
            continue
        path = media / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        image.save(path, compress_level=9)

    icon = Image.new("RGBA", (512, 512), VOID)
    icon.alpha_composite(images["nebula.png"].resize((512, 512)))
    icon.alpha_composite(stars(40, 3, 1.6).resize((512, 512)))
    mark = event_horizon(570, 8)
    icon.alpha_composite(mark, (-29, 42))
    corner = Image.new("L", (512, 512))
    ImageDraw.Draw(corner).rounded_rectangle((0, 0, 511, 511), radius=110, fill=255)
    icon.putalpha(corner)
    icon.save(output / "icon.png", compress_level=9)

    fanart = Image.new("RGBA", (1280, 720), VOID)
    fanart.alpha_composite(images["nebula.png"].resize(fanart.size))
    field = stars(260, 7, 1.8).resize(fanart.size)
    ImageDraw.Draw(field).ellipse((590, 45, 1140, 630), fill=(0, 0, 0, 0))
    fanart.alpha_composite(field)
    mark = event_horizon(926, 8)
    fanart.alpha_composite(mark, (404, 0))
    draw = ImageDraw.Draw(fanart)
    face = font(50)
    x = 130
    for char in "STARLIGHT":
        draw.text((x, 312), char, font=face, fill=FROST+(255,))
        x += draw.textlength(char, font=face) + 14
    fanart.convert("RGB").save(output / "fanart.jpg", quality=95, subsampling=0)
    return len(images) - len(background_sources) + 2


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=ROOT, help="Package root for generated art")
    args = parser.parse_args()
    print(f"Rendered {build(args.output)} assets to {args.output}")
