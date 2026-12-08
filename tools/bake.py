#!/usr/bin/env python3
"""Bake the Starlight screensaver data: real sky, light paths and the accretion disk.

Offline development tool (NumPy, Pillow, OpenEXR). The output under
``resources/data`` and ``src/Baked.h`` is committed, so a build needs no Python.

Inputs:
- ``--cosmos``: ``skin.starlight/tools``. ``render_cosmos`` holds the shared
  Schwarzschild light-path table ``u(b, phi)`` and the disk physics.
- ``--data``: a folder with
  ``milkyway_2020_4k.exr`` (NASA/GSFC Scientific Visualization Studio, Deep Star
  Maps 2020, https://svs.gsfc.nasa.gov/4851, ICRF plate carree), and
  ``hipparcos.tsv`` (ESA Hipparcos catalogue I/239 from VizieR: tab-separated
  HIP, RAICRS, DEICRS, Vmag, B-V; Vmag below 9.5).

Lengths are in hole masses (M = 1). The camera sits ``DISTANCE`` masses away.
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
HOLE_SCALE = 10.5                      # pixels per mass at 1920 x 1080
DISTANCE = FOCAL / HOLE_SCALE          # camera distance in masses
R_IN, R_OUT = 6.0, 32.0                # disk edges
ELEVATION = 10.0                       # camera height over the disk plane, degrees
BEAMING = 3.0
MAP = (1288, 728)                      # disk maps, 14 pixels per mass
MAP_SCALE = 14.0
NOISE = (4096, 512)
NOISE_GAIN = 8.0                       # texture value t decodes to NOISE_GAIN * t * t
FACE = 1024
SKY_MAX = 0.32                         # display value of sky texel 255
SKY_FLOOR, SKY_CURVE, SKY_GAIN = 0.055, 1.25, 0.075
STAR_GAIN = 30.0 / (2 * math.pi)       # peak pixel light of a V = 2 star
GLOW_MAX = 0.6
LUT = 2048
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


# ------------------------------------------------------------------ light paths

def deflection(rc, theta):
    """Bending of a ray that leaves the camera at angle theta from the hole direction.

    Close rays use the exact table for a far observer. The factor (1 + cos theta) / 2
    is the share of the path a camera at finite distance still sees; the factor also carries
    the weak field to zero at theta = pi.
    """
    table = rc.geodesics()
    b = DISTANCE * np.sin(theta)
    good = ~np.isnan(table.escape) & (table.b > rc.BC * 1.0002)
    exact = np.interp(b, table.b[good], table.escape[good] - math.pi)
    weak = 4 / np.maximum(b, 1e-9) + 15 * math.pi / (4 * np.maximum(b, 1e-9) ** 2)
    full = np.where((b < table.b[good][-1]) & (theta < math.pi / 2), exact, weak)
    return full * (1 + np.cos(theta)) / 2


def lens_tables(rc):
    """(rings, lut): the sky mesh rings (theta, beta) and the star images by source angle.

    ``lut[i]`` holds (theta, magnification) of the primary and of the secondary image
    for the source angle beta = pi * (i / (LUT - 1)) ** 2.
    """
    shadow = math.asin(rc.BC / DISTANCE)
    # Log spacing next to the shadow, where the sky winds round the hole.
    theta = np.concatenate([shadow + np.geomspace(1e-7, .3, 60000), np.linspace(shadow + .3, math.pi, 60000)[1:]])
    beta = theta - deflection(rc, theta)
    assert np.all(np.diff(beta) > 0), "the lens map must be monotonic"
    start = np.searchsorted(beta, -2.4 * math.pi)
    rings = [start]
    for index in range(start + 1, theta.size):
        if beta[index] - beta[rings[-1]] > .035 or theta[index] - theta[rings[-1]] > .035:
            rings.append(index)
    rings[-1] = theta.size - 1
    source = math.pi * np.linspace(0, 1, LUT) ** 2
    slope = np.gradient(theta, beta)
    lut = np.zeros((LUT, 4), np.float32)
    for column, target in ((0, source), (2, -source)):
        image = np.interp(target, beta, theta)
        gain = np.abs(np.sin(image) / np.maximum(np.sin(source), 1e-6) * np.interp(target, beta, slope))
        lut[:, column], lut[:, column + 1] = image, np.minimum(gain, 60.0)
    lut[0, 1] = lut[0, 3] = 60.0
    return np.stack([theta[rings], beta[rings]], -1).astype(np.float32), lut, shadow


# ------------------------------------------------------------------ sky

def blackbody(rc, temperature):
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


def stars(rc, path):
    """Hipparcos stars as (ICRS unit vector, linear RGB peak light)."""
    rows = []
    for line in path.read_text().splitlines():
        parts = line.split("\t")
        if len(parts) != 5 or not parts[0].strip().isdigit():
            continue
        try:
            rows.append((float(parts[1]), float(parts[2]), float(parts[3]), float(parts[4]) if parts[4].strip() else .6))
        except ValueError:
            continue
    data = np.array(rows)
    data = data[np.argsort(data[:, 2], kind="stable")]          # brightest first
    ra, dec = np.radians(data[:, 0]), np.radians(data[:, 1])
    direction = np.stack([np.cos(dec) * np.cos(ra), np.cos(dec) * np.sin(ra), np.sin(dec)], -1)
    bv = np.clip(data[:, 3], -.4, 2.0)
    temperature = 4600 * (1 / (.92 * bv + 1.7) + 1 / (.92 * bv + .62))      # Ballesteros 2012
    light = blackbody(rc, temperature) * (STAR_GAIN * np.power(10.0, -.4 * (data[:, 2] - 2.0)))[:, None]
    return np.concatenate([direction, light], -1).astype(np.float32)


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


# ------------------------------------------------------------------ disk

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


def disk_maps(rc):
    """Per-pixel disk crossings for the far observer, unrolled (disk axis is map up).

    Returns ``orders`` (two RGBA float16 maps: azimuth with two branch cuts, radius,
    weight) and ``extra`` (RGBA8: sky transmission, tinted glow, white glow, jet base).
    The weight of the third crossing (the photon ring) rides on the second map.
    """
    s = 2
    width, height = MAP[0] * s, MAP[1] * s
    scale = MAP_SCALE * s
    table = rc.geodesics()
    elev = math.radians(ELEVATION)
    alpha, beta = np.meshgrid((np.arange(width) - (width - 1) / 2) / scale,
                              ((height - 1) / 2 - np.arange(height)) / scale)
    alpha, beta = alpha.astype(np.float32), beta.astype(np.float32)
    b = np.hypot(alpha, beta) + 1e-6
    psi = np.arctan2(beta, alpha)
    bi = table.index(b)
    first = np.mod(np.arctan2(np.sin(psi) * math.cos(elev), math.sin(elev)) + math.pi / 2, math.pi)
    transmit = np.ones_like(b)
    layers = []
    for order in range(3):
        phi = first + order * math.pi
        u = table.u(bi, phi)
        valid = (u > 1 / (R_OUT + 1)) & (u < 1 / (R_IN - .5))
        r = np.where(valid, 1 / np.maximum(u, 1e-6), R_IN)
        px = r * np.sin(phi) * np.cos(psi)
        pz = r * (np.cos(phi) * math.cos(elev) - np.sin(phi) * np.sin(psi) * math.sin(elev))
        theta = np.arctan2(pz, px)
        rr = np.maximum(r, R_IN)
        shift = (1 + np.power(rr, -1.5) * alpha * math.cos(elev)) / np.sqrt(np.maximum(1 - 3 / rr, 1e-3))
        flux = np.where(r > R_IN, (1 - np.sqrt(R_IN / rr)) / rr ** 3, 0) / 2.63e-4
        edge = rc.smoothstep(R_IN, R_IN + .8, r) * (1 - rc.smoothstep(R_OUT - 6.5, R_OUT, r))
        light = np.where(valid, flux * edge, 0)
        opacity = np.where(valid, np.clip(edge * (.55 + .4 * rc.smoothstep(0, 1.2, light)), 0, .96), 0)
        layers.append((valid, theta, r, transmit * light * np.power(1 / np.maximum(shift, 1e-3), BEAMING)))
        transmit = transmit * (1 - opacity)
    escape = table.escape_angle(bi)
    shadow = (np.isnan(escape) | (escape < 0)).astype(np.float32)
    total = layers[0][3] + layers[1][3] + layers[2][3]
    norm = 2.2 / np.percentile(total[total > 1e-4], 99.6)
    orders = []
    for index in (0, 1):
        valid, theta, r, weight = layers[index]
        if index == 1:
            weight = weight + layers[2][3]
        count = np.maximum(rc.downsample(valid.astype(np.float32), s), 1e-6)
        ua = theta / (2 * math.pi) + .5
        mean = lambda field: rc.downsample(np.where(valid, field, 0).astype(np.float32), s) / count
        radius = np.where(count > 1e-5, mean(r), R_IN)
        orders.append(np.dstack([mean(ua), mean(np.mod(ua + .5, 1.0)), radius,
                                 rc.downsample((weight * norm).astype(np.float32), s)]).astype(np.float16))
    # Glow from the mean disk, split into the tinted share and the white-hot share.
    level = total * norm
    exposed = level * np.sqrt(np.minimum(level / 2.2, 4.0))
    core = np.clip(level / 2.2 - .55, 0, 1)
    quiet = 1 - .9 * rc.blur(shadow, scale * .12)

    def glow(light):
        wide = (.10 * rc.blur(light, scale * .35) + .05 * rc.blur(light, scale * 1.5)
                + .03 * rc.blur(light, scale * 5.0) + .012 * rc.blur(light, scale * 14.0))
        return rc.downsample((wide * quiet).astype(np.float32), s)

    y, x = np.mgrid[0:MAP[1], 0:MAP[0]]
    window = (rc.smoothstep(0, 90, np.minimum(x, MAP[0] - 1 - x)) * rc.smoothstep(0, 70, np.minimum(y, MAP[1] - 1 - y)))
    jet = rc.lensed_jet(MAP[0], MAP[1], MAP_SCALE, elevation=ELEVATION, roll=0.0)
    jet = rc.tonemap(1.5 * jet / np.percentile(jet, 99.9))

    def byte(value):
        return np.clip(np.round(np.sqrt(np.clip(value, 0, 1)) * 255), 0, 255).astype(np.uint8)

    extra = np.dstack([np.clip(np.round(rc.downsample(transmit * (1 - shadow), s) * 255), 0, 255).astype(np.uint8),
                       byte(glow(exposed * (1 - core)) * window / GLOW_MAX),
                       byte(glow(exposed * core) * window / GLOW_MAX), byte(jet * window)])
    return orders, extra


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


def header(rings, lut, star_count, shadow, cells, pad, glyph_scale):
    rows = ",\n".join(f"  {{'{c}', {s}, {x}, {y}, {w}, {h}, {a:.4f}f}}" for c, s, x, y, w, h, a in cells)
    return f"""// Generated by tools/bake.py. Do not edit.
#pragma once
namespace starlight::baked
{{
inline constexpr unsigned Magic = 0x{MAGIC:08X};
inline constexpr float Focal = {FOCAL:.6f}f;          // pixels per radian at 1920 x 1080
inline constexpr float Distance = {DISTANCE:.6f}f;       // camera distance in hole masses
inline constexpr float Shadow = {shadow:.8f}f;        // angular radius of the shadow
inline constexpr float DiskInner = {R_IN:.1f}f, DiskOuter = {R_OUT:.1f}f;
inline constexpr float Elevation = {math.radians(ELEVATION):.8f}f;
inline constexpr int MapWidth = {MAP[0]}, MapHeight = {MAP[1]};
inline constexpr float MapScale = {MAP_SCALE:.1f}f;          // map pixels per mass
inline constexpr int NoiseWidth = {NOISE[0]}, NoiseHeight = {NOISE[1]};
inline constexpr float NoiseGain = {NOISE_GAIN:.1f}f, GlowMax = {GLOW_MAX:.2f}f, SkyMax = {SKY_MAX:.2f}f;
inline constexpr int Face = {FACE}, Rings = {len(rings)}, Lut = {len(lut)}, Stars = {star_count};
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
    parser.add_argument("--only", nargs="*", default=[], help="lens, stars, sky, disk, glyphs")
    args = parser.parse_args()
    sys.path.insert(0, str(args.cosmos))
    import render_cosmos as rc
    rc.R_OUT, rc.SPREAD = R_OUT, 0.0
    wanted = lambda name: not args.only or name in args.only
    OUT.mkdir(parents=True, exist_ok=True)
    rings, lut, shadow = lens_tables(rc)
    catalogue = stars(rc, args.data / "hipparcos.tsv")
    atlas, cells, pad, glyph_scale = glyphs()
    if wanted("lens"):
        write("lens.bin", (len(rings), len(lut), 0), rings, lut)
    if wanted("stars"):
        write("stars.bin", (len(catalogue), 6, 0), catalogue)
    if wanted("glyphs"):
        write("glyphs.bin", (atlas.shape[1], atlas.shape[0], 1), atlas)
    if wanted("sky"):
        write("sky.bin", (FACE, FACE, 3), sky_cube(rc, args.data / "milkyway_2020_4k.exr"))
    if wanted("disk"):
        orders, extra = disk_maps(rc)
        write("disk0.bin", (MAP[0], MAP[1], 4), orders[0])
        write("disk1.bin", (MAP[0], MAP[1], 4), orders[1])
        write("disk2.bin", (MAP[0], MAP[1], 4), extra)
        write("noise.bin", (NOISE[0], NOISE[1], 1), gas_texture(rc))
    (ROOT / "src").mkdir(exist_ok=True)
    (ROOT / "src/Baked.h").write_text(header(rings, lut, len(catalogue), shadow, cells, pad, glyph_scale))
    print("rings", len(rings), "stars", len(catalogue), "glyphs", len(cells))


if __name__ == "__main__":
    main()
