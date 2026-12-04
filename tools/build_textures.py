#!/usr/bin/env python3
"""Render deterministic Starlight art with Pillow. No runtime image library is required."""

import argparse
import math
from pathlib import Path
import random

from PIL import Image, ImageDraw, ImageFilter, ImageFont
from functools import lru_cache

ROOT = Path(__file__).resolve().parents[1]
MEDIA = Path("resources/skins/Default/media")
VOID = (3, 5, 10, 255)
FROST = (244, 247, 251)
GOLD = (245, 194, 122)
WARM = (255, 246, 228)
# Sprite boxes keep one transparent texel ring, so Kodi samples them like the full layer.
EVENT_HORIZON_BOX = (65, 55, 445, 322)
# Nebula boxes are in the 256x144 grid: one texel covers 8x8 logical pixels.
NEBULA_BOXES = {"primary": (0, 0, 238, 106), "secondary": (122, 70, 256, 144)}
# Near-star boxes are in the 1024x576 grid: one texel covers 2x2 logical pixels.
NEAR_STAR_BOXES = ((16, 318, 343, 366), (49, 160, 381, 170), (55, 447, 121, 515),
                   (113, 53, 225, 129), (193, 216, 396, 261), (422, 11, 481, 374),
                   (428, 515, 561, 531), (542, 319, 711, 392), (800, 41, 1016, 166),
                   (800, 281, 811, 410), (945, 429, 1016, 548))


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


@lru_cache(maxsize=4)
def nebula(part=None):
    size = (768, 432)
    result = Image.new("RGBA", size)
    clouds = ((520, 420, 620, 260, -18, (58, 79, 138), 0.35),
              (1500, 820, 560, 220, 12, (122, 74, 138), 0.25),
              (1340, 330, 420, 300, 0, GOLD, 0.12))
    for index, (cx, cy, rx, ry, angle, colour, strength) in enumerate(clouds):
        if part is not None:
            if (index == 1) != (part == 'secondary'):
                continue
            colour = (255, 255, 255)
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


def sprites(image, *boxes):
    """Crop disjoint boxes that hold every visible texel inside a transparent ring.

    Clamp-to-edge sampling of each crop then matches the uncropped texture.
    """
    alpha = image.getchannel("A")
    rest, covered = alpha.copy(), Image.new("L", image.size)
    for box in boxes:
        ring = alpha.crop(box)
        ring.paste(0, (int(box[0] > 0), int(box[1] > 0), ring.width - (box[2] < image.width),
                       ring.height - (box[3] < image.height)))
        if covered.crop(box).getbbox() or ring.getbbox():
            raise ValueError(f"Sprite box {box} overlaps or has no transparent ring")
        covered.paste(255, box)
        rest.paste(0, box)
    if rest.getbbox():
        raise ValueError(f"Visible texels outside sprite boxes: {rest.getbbox()}")
    return [image.crop(box) for box in boxes]


def smoothstep(low, high, value):
    fraction = max(0, min(1, (value-low)/(high-low)))
    return fraction*fraction*(3-2*fraction)


@lru_cache(maxsize=8)
def horizon(size, radius, tilt=-8):
    """D1: an eight-degree near disk, two lens images and a black shadow.

    Sample each radial filament across a narrow Gaussian band. Pillow rotates
    the oversampled field and supplies the same quantized glow as the draft.
    """
    width, height = size
    count = width*height
    near, upper, lower = ([0.0]*count for _ in range(3))
    elevation = math.sin(math.radians(8))
    line_width, lens_width = .018, .030
    step = (3.03-1.24)/127
    for column in range(width):
        x = (column-(width-1)/2)/radius
        for ring in range(128):
            r = 1.24+ring*step
            weight = smoothstep(1.24, 1.38, r)*(1-smoothstep(2.36, 3.03, r))
            weight *= math.exp(-(r-1.24)/.63)*(1+.095*math.sin(45*r)+.035*math.sin(93*r))
            if not weight or abs(x) >= r:
                continue
            upper_r = 1.16+.32*(r-1.24)
            lower_r = 1.075+.29*(r-1.24)
            join_upper = math.sqrt(r*r-upper_r*upper_r)*elevation
            join_lower = math.sqrt(r*r-lower_r*lower_r)*elevation
            curves = [(near, math.sqrt(r*r-x*x)*elevation, line_width,
                       smoothstep(0, .07, r-abs(x)))]
            if abs(x) < upper_r:
                curves.append((upper, join_upper-(1.13+.10*(r-1.24)+join_upper)*math.sqrt(1-(x/upper_r)**2),
                               lens_width, smoothstep(0, .045, upper_r-abs(x))))
            if abs(x) < lower_r:
                curves.append((lower, join_lower+(1.045+.15*(r-1.24)-join_lower)*math.sqrt(1-(x/lower_r)**2),
                               lens_width, smoothstep(0, .045, lower_r-abs(x))))
            for field, centre, sigma, valid in curves:
                centre = centre*radius+(height-1)/2
                spread = sigma*radius
                amplitude = weight*valid*step/.055
                for row in range(max(0, math.floor(centre-6*spread)), min(height, math.ceil(centre+6*spread)+1)):
                    field[row*width+column] += amplitude*math.exp(-.5*((row-centre)/spread)**2)
    back_raw, near_raw = bytearray(count), bytearray(count)
    photons = [0.0]*count
    for row in range(height):
        y = (row-(height-1)/2)/radius
        for column in range(width):
            index = row*width+column
            x = (column-(width-1)/2)/radius
            approach = 1/(1+math.exp(max(-30, min(30, x*2))))
            beaming = .40+1.40*approach
            near[index] *= beaming*.88
            photon = math.exp(-.5*((math.hypot(x, y)-1.015)/.012)**2)*(.75+.35*approach)
            photons[index] = photon
            back = upper[index]*beaming*.55+lower[index]*beaming*.105+photon*1.65
            upper[index] = 1-math.exp(-back)
            lower[index] = 1-math.exp(-near[index])
            back_raw[index] = int(upper[index]*255)
            near_raw[index] = int(lower[index]*255)
    def blur(data, extent):
        return Image.frombytes('L', size, bytes(data)).filter(ImageFilter.GaussianBlur(extent)).tobytes()
    back_soft, back_wide = blur(back_raw, radius*.10), blur(back_raw, radius*.32)
    near_soft, near_wide = blur(near_raw, radius*.055), blur(near_raw, radius*.21)
    pixels = bytearray(count*4)
    gold, frost = (245/255, 194/255, 122/255), (244/255, 247/255, 251/255)
    for row in range(height):
        y = (row-(height-1)/2)/radius
        for column in range(width):
            index = row*width+column
            x = (column-(width-1)/2)/radius
            distance = math.hypot(x, y)
            outside = smoothstep(.995, 1.005, distance)
            back = (upper[index]+back_soft[index]/255*.42+back_wide[index]/255*.26)*outside
            glow = near_soft[index]/255*.26+near_wide[index]/255*.15
            if distance < .995:
                glow *= smoothstep(.002, .035, near[index])
            energy = min(1, back+lower[index]+glow)
            approach = 1/(1+math.exp(max(-30, min(30, x*2))))
            white = min(.95, .10+.55*approach+.19*lower[index]+.15*photons[index])
            rgb = [energy*(a*(1-white)+b*white) for a,b in zip(gold, frost)]
            alpha = max(max(rgb), 1-outside)
            offset = index*4
            for channel, value in enumerate(rgb):
                pixels[offset+channel] = round(max(0, min(1, value/max(alpha, 1e-6)))*255)
            pixels[offset+3] = round(max(0, min(1, alpha))*255)
    # Pillow's positive angle is counter-clockwise; the draft uses screen axes.
    return Image.frombytes('RGBA', size, bytes(pixels)).rotate(-tilt, Image.Resampling.BICUBIC)


def event_horizon(width=512, tilt=20):
    """Render D1 at twice the sprite size, with the approved screen rotation."""
    return horizon((width*2, round(width*.75)*2), 140*width/512, -tilt).resize(
        (width, round(width*.75)), Image.Resampling.LANCZOS)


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
        "stars-far.png": stars(260, 21, 0.8),
        "stars-mid.png": stars(120, 22, 1.3, True),
        "stars-near.png": stars(40, 23, 2.2, True),
        "stars-quiet.png": stars(220, 13, 1.6, True),
        "event-horizon.png": event_horizon(),
        "twinkle.png": sparkle(),
        "planet.png": planet(),
        "comet.png": streak(),
        "meteor.png": streak(False),
    }
    # Bake the haze and dense star layers into one opaque background per style.
    for style in ('deep', 'quiet'):
        field = Image.new('RGBA', (1024, 576), VOID)
        for name in (('stars-far.png', 'stars-mid.png') if style == 'deep' else ('stars-quiet.png',)):
            field.alpha_composite(images[name])
        images['field-' + style + '.png'] = field.convert('RGB')
    for index, sprite in enumerate(sprites(images['stars-near.png'], *NEAR_STAR_BOXES), 1):
        images[f'stars-near/{index:02}.png'] = sprite
    # Preserve installed branding. Only the independent runtime scene uses masks.
    for name in ('event-horizon.png', 'twinkle.png', 'comet.png', 'meteor.png'):
        original = images[name]
        image = Image.new('RGBA', original.size)
        image.putdata([(max(r, g, b),) * 3 + (a,) for r, g, b, a in original.getdata()])
        images[name] = image
    images['event-horizon.png'], = sprites(images['event-horizon.png'], EVENT_HORIZON_BOX)
    # The blurred clouds are smooth enough for a third of the texels.
    for part, name in (('primary', 'nebula.png'), ('secondary', 'nebula-secondary.png')):
        small = nebula(part).resize((256, 144), Image.Resampling.BOX)
        images[name], = sprites(small, NEBULA_BOXES[part])
    face = font(64)
    for value in [f"{n:02}" for n in range(60)] + [str(n) for n in range(1, 10)]:
        image = Image.new("RGBA", (80, 90))
        draw = ImageDraw.Draw(image)
        draw.text((78, 18), value, font=face, anchor="rt", fill=FROST+(89,))
        images[f"clock/{value}.png"] = image
    colon = Image.new("RGBA", (18, 90))
    ImageDraw.Draw(colon).text((9, 18), ":", font=face, anchor="mt", fill=FROST+(89,))
    images["clock/colon.png"] = colon
    intermediates = {"stars-far.png", "stars-mid.png", "stars-near.png", "stars-quiet.png"}
    for relative, image in images.items():
        if relative in intermediates:
            continue
        path = media / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        image.save(path, compress_level=9)

    icon = Image.new("RGBA", (512, 512), VOID)
    icon.alpha_composite(nebula().resize((512, 512)))
    icon.alpha_composite(stars(40, 3, 1.6).resize((512, 512)))
    mark = event_horizon(570, 8)
    icon.alpha_composite(mark, (-29, 42))
    corner = Image.new("L", (512, 512))
    ImageDraw.Draw(corner).rounded_rectangle((0, 0, 511, 511), radius=110, fill=255)
    icon.putalpha(corner)
    icon.save(output / "icon.png", compress_level=9)

    fanart = Image.new("RGBA", (1280, 720), VOID)
    fanart.alpha_composite(nebula().resize(fanart.size))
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
    return len(images) - len(intermediates) + 2


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=ROOT, help="Package root for generated art")
    args = parser.parse_args()
    print(f"Rendered {build(args.output)} assets to {args.output}")
