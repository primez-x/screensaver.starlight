#!/usr/bin/env python3
"""Bake the Starlight screensaver data: the real sky, the disk gas and the clock glyphs.

Offline development tool (NumPy, Pillow, OpenEXR). The output under
``resources/data`` and ``src/Baked.h`` is committed, so a build needs no Python.

Inputs:
- ``--cosmos``: ``skin.starlight/tools``. ``render_cosmos`` holds shared image helpers.
- ``--data``: a folder with
  ``milkyway_2020_4k.exr`` (NASA/GSFC Scientific Visualization Studio, Deep Star
  Maps 2020, https://svs.gsfc.nasa.gov/4851, ICRF plate carree), and
  ``hipparcos.tsv`` (ESA Hipparcos catalogue I/239 from VizieR: tab-separated
  HIP, RAICRS, DEICRS, Vmag, B-V, Plx, e_Plx; Vmag below 9.5).

The light paths round the hole are not baked: ``src/Paths.cpp`` computes them for the camera of each frame.
"""

import argparse
import math
from pathlib import Path
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "resources/data"
MAGIC = 0x31444C53                     # "SLD1"

FOV = math.radians(60.0)               # horizontal field of view
FOCAL = 960 / math.tan(FOV / 2)        # pixels per radian at 1920 x 1080
R_IN, R_OUT = 6.0, 32.0                # disk edges in hole masses
NOISE = (4096, 512)
NOISE_GAIN = 8.0                       # texture value t decodes to NOISE_GAIN * t * t
FACE = 1024
SKY_MAX = 0.32                         # display value of sky texel 255
SKY_FLOOR, SKY_CURVE, SKY_GAIN = 0.055, 1.25, 0.075
STAR_GAIN = 30.0 / (2 * math.pi)       # peak pixel light of a V = 2 star
FAR_STAR = 1500.0                      # parsecs: the place of a star without a usable distance
MONTHS = ("JANUARY", "FEBRUARY", "MARCH", "APRIL", "MAY", "JUNE", "JULY",
          "AUGUST", "SEPTEMBER", "OCTOBER", "NOVEMBER", "DECEMBER")


def write(name, header, *arrays):
    """One data file: magic, three header integers, then raw little-endian arrays."""
    path = OUT / name
    with open(path, "wb") as handle:
        handle.write(struct.pack("<4I", MAGIC, *header))
        for array in arrays:
            handle.write(np.ascontiguousarray(array).tobytes())
    print("wrote", path, path.stat().st_size)


# ------------------------------------------------------------------ sky

def blackbody(temperature):
    """Linear sRGB chromaticity of a black body (largest channel 1): Planck law times CIE 1931 (Wyman fit)."""
    lam = np.arange(380.0, 781.0, 5.0)

    def lobe(centre, low, high):
        t = (lam - centre) * np.where(lam < centre, low, high)
        return np.exp(-.5 * t * t)

    xb = .362 * lobe(442.0, .0624, .0374) + 1.056 * lobe(599.8, .0264, .0323) - .065 * lobe(501.1, .0490, .0382)
    yb = .821 * lobe(568.8, .0213, .0247) + .286 * lobe(530.9, .0613, .0322)
    zb = 1.217 * lobe(437.0, .0845, .0278) + .681 * lobe(459.0, .0385, .0725)
    T = np.asarray(temperature, np.float64)[..., None]
    planck = 1.0 / (np.power(lam * 1e-9, 5) * np.expm1(1.4387769e-2 / (lam * 1e-9 * T)))
    X, Y, Z = (planck * xb).sum(-1), (planck * yb).sum(-1), (planck * zb).sum(-1)
    rgb = np.clip(np.stack([3.2406 * X - 1.5372 * Y - .4986 * Z, -.9689 * X + 1.8758 * Y + .0415 * Z,
                            .0557 * X - .2040 * Y + 1.0570 * Z], -1), 0, None)
    return (rgb / rgb.max(-1, keepdims=True)).astype(np.float32)


def stars(path):
    """Hipparcos stars at their measured places, brightest first: (x, y, z in parsecs, peak light at 10 parsecs, r, g, b).

    The axes are ICRS with the Sun at the origin. A parallax under 1.2 mas or with an error over 40 % gives
    no usable distance: such a star stays ``FAR_STAR`` parsecs away, where the camera never travels.
    """
    rows = []
    number = lambda text, default: float(text) if text.strip() else default
    for line in path.read_text().splitlines():
        parts = line.split("\t")
        if len(parts) != 7 or not parts[0].strip().isdigit():
            continue
        try:
            rows.append((float(parts[1]), float(parts[2]), float(parts[3]), number(parts[4], .6), number(parts[5], 0.0), number(parts[6], 99.0)))
        except ValueError:
            continue
    data = np.array(rows)
    data = data[np.argsort(data[:, 2], kind="stable")]          # brightest first
    ra, dec = np.radians(data[:, 0]), np.radians(data[:, 1])
    direction = np.stack([np.cos(dec) * np.cos(ra), np.cos(dec) * np.sin(ra), np.sin(dec)], -1)
    parallax, error = data[:, 4], data[:, 5]
    near = (parallax > 1.2) & (error < .4 * parallax)
    distance = np.where(near, 1000 / np.maximum(parallax, 1e-3), FAR_STAR)
    bv = np.clip(data[:, 3], -.4, 2.0)
    temperature = 4600 * (1 / (.92 * bv + 1.7) + 1 / (.92 * bv + .62))      # Ballesteros 2012
    light = STAR_GAIN * np.power(10.0, -.4 * (data[:, 2] - 2.0)) * (distance / 10) ** 2
    print("stars with a usable distance", int(near.sum()), "of", len(data))
    return np.concatenate([direction * distance[:, None], light[:, None], blackbody(temperature)], -1).astype(np.float32)


def sky_cube(rc, path):
    """The Milky Way glow as six display-space cube faces (OpenGL face order and layout)."""
    import OpenEXR
    glow = OpenEXR.File(str(path)).channels()["RGB"].pixels.astype(np.float32)
    glow = np.power(np.clip(rc.blur(glow, .7) - SKY_FLOOR, 0, None), SKY_CURVE) * SKY_GAIN
    span = (np.arange(FACE, dtype=np.float64) + .5) / FACE * 2 - 1
    s, t = np.meshgrid(span, span)
    one = np.ones_like(s)
    faces = []
    for x, y, z in ((one, -t, -s), (-one, -t, s), (s, one, t), (s, -one, -t), (s, -t, one), (-s, -t, -one)):
        norm = np.sqrt(x * x + y * y + z * z)
        ra, dec = np.arctan2(y, x), np.arcsin(z / norm)
        u = np.mod(.5 - ra / (2 * math.pi), 1.0) * glow.shape[1] - .5
        v = (.5 - dec / math.pi) * glow.shape[0] - .5
        display = rc.to_display(rc.tonemap(rc.sample(glow, u, v, wrap_x=True)))
        faces.append(np.clip(np.round(display / SKY_MAX * 255), 0, 255).astype(np.uint8))
    return np.stack(faces)


# ------------------------------------------------------------------ disk gas

def gas_texture(rc, seed=7):
    """Disk gas by (radius, azimuth): soft sheared clouds with fine filaments on trailing spirals."""
    shape = (512, 4096)
    clouds = rc.fractal_noise(shape, seed, beta=3.0, stretch=(1.0, 1 / 9), low=2)
    filaments = rc.fractal_noise(shape, seed + 1, beta=2.2, stretch=(1.0, 1 / 22), low=8)
    gas = np.exp(.62 * (.85 * clouds + .22 * filaments)).astype(np.float32)
    gas /= gas.mean()
    width, height = NOISE
    radius = R_IN + (np.arange(height) + .5) / height * (R_OUT - R_IN)
    row = np.log(radius / R_IN) / math.log(R_OUT / R_IN) * (shape[0] - 1)
    turn = 2.2 * np.log(radius / R_IN) / (2 * math.pi) * shape[1]
    column = np.arange(width)[None, :] * (shape[1] / width) + turn[:, None]
    linear = rc.sample(gas, column, np.repeat(row[:, None], width, 1), wrap_x=True)
    return np.clip(np.round(np.sqrt(linear / NOISE_GAIN) * 255), 0, 255).astype(np.uint8)


# ------------------------------------------------------------------ clock glyphs

def glyphs():
    """Manrope coverage atlas at twice the 1080p size, and (name, set, x, y, w, h, advance) rows."""
    path = str(ROOT / "tools/fonts/manrope.woff2")
    sets = (("clock", 104, 200, "0123456789:"), ("date", 22, 400, "".join(sorted(set("".join(MONTHS)))) + "0123456789"))
    pad, scale = 4, 2
    cells, x, y, line = [], 0, 0, 0
    atlas = Image.new("L", (2048, 512))
    for index, (_, size, weight, characters) in enumerate(sets):
        face = ImageFont.truetype(path, size * scale)
        face.set_variation_by_axes([weight])
        ascent, descent = face.getmetrics()
        height = ascent + descent + 2 * pad
        for character in characters:
            advance = face.getlength(character)
            width = math.ceil(advance) + 2 * pad
            if x + width > atlas.width:
                x, y = 0, y + line
            ImageDraw.Draw(atlas).text((x + pad, y + pad), character, font=face, fill=255)
            cells.append((character, index, x, y, width, height, advance / scale))
            x, line = x + width, max(line, height)
        x, y, line = 0, y + line, 0
    assert y <= atlas.height
    return np.asarray(atlas), cells, pad / scale, scale


def header(star_count, cells, pad, glyph_scale):
    rows = ",\n".join(f"  {{'{c}', {s}, {x}, {y}, {w}, {h}, {a:.4f}f}}" for c, s, x, y, w, h, a in cells)
    return f"""// Generated by tools/bake.py. Do not edit.
#pragma once
namespace starlight::baked
{{
inline constexpr unsigned Magic = 0x{MAGIC:08X};
inline constexpr float Focal = {FOCAL:.6f}f;          // pixels per radian at 1920 x 1080
inline constexpr float DiskInner = {R_IN:.1f}f, DiskOuter = {R_OUT:.1f}f;
inline constexpr int NoiseWidth = {NOISE[0]}, NoiseHeight = {NOISE[1]};
inline constexpr float NoiseGain = {NOISE_GAIN:.1f}f, SkyMax = {SKY_MAX:.2f}f;
inline constexpr int Face = {FACE}, Stars = {star_count};
inline constexpr int AtlasWidth = 2048, AtlasHeight = 512;
inline constexpr float GlyphPad = {pad:.1f}f, GlyphScale = {glyph_scale:.1f}f;
struct Glyph {{ char character; int set, x, y, width, height; float advance; }};
inline constexpr Glyph Glyphs[] = {{
{rows}
}};
inline constexpr const char* Months[] = {{{", ".join(f'"{m}"' for m in MONTHS)}}};
}}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--cosmos", type=Path, default=ROOT.parent / "skin.starlight/tools")
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--only", nargs="*", default=[], help="stars, sky, gas, glyphs")
    args = parser.parse_args()
    sys.path.insert(0, str(args.cosmos))
    import render_cosmos as rc
    wanted = lambda name: not args.only or name in args.only
    OUT.mkdir(parents=True, exist_ok=True)
    catalogue = stars(args.data / "hipparcos.tsv")
    atlas, cells, pad, glyph_scale = glyphs()
    if wanted("stars"):
        write("stars.bin", (len(catalogue), 7, 0), catalogue)
    if wanted("glyphs"):
        write("glyphs.bin", (atlas.shape[1], atlas.shape[0], 1), atlas)
    if wanted("sky"):
        write("sky.bin", (FACE, FACE, 3), sky_cube(rc, args.data / "milkyway_2020_4k.exr"))
    if wanted("gas"):
        write("noise.bin", (NOISE[0], NOISE[1], 1), gas_texture(rc))
    (ROOT / "src").mkdir(exist_ok=True)
    (ROOT / "src/Baked.h").write_text(header(len(catalogue), cells, pad, glyph_scale))
    print("stars", len(catalogue), "glyphs", len(cells))


if __name__ == "__main__":
    main()
