#!/usr/bin/env python3
"""Bake the Starlight screensaver data: the real sky, the disk gas, the ringed planet, the nebula, the galaxy and the clock glyphs.

Offline development tool (NumPy, Pillow, OpenEXR). The output under
``resources/data`` and ``src/Baked.h`` is committed, so a build needs no Python.

Inputs:
- ``--cosmos``: ``skin.starlight/tools``. ``render_cosmos`` holds shared image helpers.
- ``--data``: a folder with
  ``milkyway_2020_4k.exr`` (NASA/GSFC Scientific Visualization Studio, Deep Star
  Maps 2020, https://svs.gsfc.nasa.gov/4851, ICRF plate carree),
  ``hipparcos.tsv`` (ESA Hipparcos catalogue I/239 from VizieR: tab-separated
  HIP, RAICRS, DEICRS, Vmag, B-V, Plx, e_Plx; Vmag below 9.5), and
  ``milkyway_top.jpg`` (top view of the Milky Way, artist's concept ssc2008-10a1,
  NASA/JPL-Caltech/R. Hurt (SSC/Caltech),
  https://www.spitzer.caltech.edu/image/ssc2008-10a1-the-milky-way-galaxy, 3000 pixels square).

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
PLANET = (2048, 1024)                  # surface map of the ringed planet
PLANET_POLAR = 0.902                   # polar radius of the planet in equatorial radii (Saturn)
RINGS = 4096                           # samples of the ring profile
RING_IN, RING_OUT = 1.20, 2.36         # ends of the ring profile in planet radii
RING_DEPTH = 256                       # samples of the ring depth in Baked.h, for the light of the star behind the rings
MOON = (1024, 512)                     # surface map of a moon
CLOUDS = 128                           # samples per edge of the tiling cloud noise of the nebula
NEBULA = 128                           # samples per edge of the gas column of the nebula
NEBULA_HALF = 1.08                     # half size of the column cube in nebula radii
NEBULA_STAR = (0.05, -0.02, 0.06)      # place of the star group in nebula radii
NEBULA_SEED = 0.0                      # offset into the cloud noise
COLUMN_MAX = 1.0                       # gas column of column texel 255, on a square-root scale
SUPERGIANT = (88.7929, 7.4071)         # ICRS place on the sky of the red supergiant that the flight visits (Betelgeuse)
# The star cluster that the flight visits, the Pleiades: place on the sky, distance in parsecs, the window on the sky in
# degrees and the parallax range in milliarcseconds that select the members of the catalogue.
CLUSTER = dict(ra=56.75, dec=24.12, distance=135.0, window=2.0, parallax=(5.5, 11.5))
CLUSTER_DEPTH = 1.3                    # scatter of the members along the line of sight in parsecs: the size of the cluster
CLUSTER_MODEL = 260                    # model members: the faint stars of the cluster that the catalogue does not hold
CLUSTER_BRIGHT = 12                    # brightest members in Baked.h: these light the dust and show a glare
FAR_STAR = 1500.0                      # parsecs: the place of a star without a usable distance
# The top view of the galaxy: samples per edge; the place of the Sun in the picture (from the left, from the top;
# longitude 0 points up); the width of the picture in kiloparsecs.
GALAXY_MAP = 2048
GALAXY_SUN = (0.5, 0.6903)
GALAXY_WIDTH = 40.8
FAR_GALAXIES = 900                     # faint smudges at infinity: the far galaxies of the deep sky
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


def colour_of(bv):
    """Linear RGB colour of a star by the B-V colour index (Ballesteros 2012)."""
    bv = np.clip(bv, -.4, 2.0)
    return blackbody(4600 * (1 / (.92 * bv + 1.7) + 1 / (.92 * bv + .62)))


def stars(path):
    """The stars of the flight: (x, y, z in parsecs, peak light at 10 parsecs, r, g, b), and the star cluster.

    Hipparcos stars stand at their measured places. The axes are ICRS with the Sun at the origin. A parallax under
    1.2 mas or with an error over 40 % gives no usable distance: such a star stays ``FAR_STAR`` parsecs away, where
    the camera never travels.

    The catalogue spreads the members of the star cluster over about 40 parsecs along the line to the Sun, because
    the parallax error is larger than the cluster. All members go to the distance of the cluster, with a depth
    scatter of the cluster size, and keep their light as seen from the Sun. Model stars join them: the faint
    members of the cluster that the catalogue does not hold.

    The order of the rows: the members of the cluster first, the brightest member first; then the other stars, the
    brightest as seen from the Sun first. The star shader and tests/run.py rely on that order.

    Returns (stars, count of cluster members, centre of the cluster).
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
    ra, dec = np.radians(data[:, 0]), np.radians(data[:, 1])
    direction = np.stack([np.cos(dec) * np.cos(ra), np.cos(dec) * np.sin(ra), np.sin(dec)], -1)
    parallax, error = data[:, 4], data[:, 5]
    near = (parallax > 1.2) & (error < .4 * parallax)
    distance = np.where(near, 1000 / np.maximum(parallax, 1e-3), FAR_STAR)
    light = STAR_GAIN * np.power(10.0, -.4 * (data[:, 2] - 2.0)) * (distance / 10) ** 2
    print("stars with a usable distance", int(near.sum()), "of", len(data))
    # The cluster, in the order of the catalogue file.
    rng = np.random.default_rng(9)
    ra, dec = np.radians(CLUSTER["ra"]), np.radians(CLUSTER["dec"])
    toward = np.array([np.cos(dec) * np.cos(ra), np.cos(dec) * np.sin(ra), np.sin(dec)])
    centre = toward * CLUSTER["distance"]
    low, high = (1000 / v for v in CLUSTER["parallax"][::-1])
    member = (np.degrees(np.arccos(np.clip(direction @ toward, -1, 1))) < CLUSTER["window"]) & (distance > low) & (distance < high)
    depth = CLUSTER["distance"] + rng.normal(0, CLUSTER_DEPTH, int(member.sum()))
    light[member] *= (depth / distance[member]) ** 2
    distance[member] = depth
    field = np.concatenate([direction * distance[:, None], light[:, None], colour_of(data[:, 3])], -1).astype(np.float32)
    others = field[~member][np.argsort(data[~member, 2], kind="stable")]
    # Model members.
    place = rng.normal(0, 1.0, (CLUSTER_MODEL, 3)) * (1.7 / np.sqrt(np.maximum(rng.random(CLUSTER_MODEL) ** (-2 / 3) - 1, .05)))[:, None]
    place = centre + np.clip(place, -9, 9)
    absolute = rng.uniform(3.8, 9.5, CLUSTER_MODEL)
    bv = np.interp(absolute, [3, 4, 5, 6, 8, 10], [.42, .55, .68, .85, 1.25, 1.5]) + rng.normal(0, .05, CLUSTER_MODEL)
    model = np.concatenate([place, (STAR_GAIN * np.power(10.0, -.4 * (absolute - 2.0)))[:, None], colour_of(bv)], -1).astype(np.float32)
    print("cluster members", int(member.sum()), "model members", CLUSTER_MODEL)
    members = np.concatenate([field[member], model])
    members = members[np.argsort(-members[:, 3], kind="stable")]
    return np.concatenate([members, others]), len(members), centre


def far_galaxies():
    """The far galaxies as free point lights: direction, -1 (no lens), light, size in pixels.

    The camera shows them only where the exposure opens up, outside the star layer of the Milky Way.
    """
    rng = np.random.default_rng(21)
    direction = rng.normal(size=(FAR_GALAXIES, 3))
    direction /= np.linalg.norm(direction, axis=1, keepdims=True)
    light = (.0005 * rng.pareto(2.0, FAR_GALAXIES).clip(0, 14) + .0003)[:, None] * np.stack(
        [np.ones(FAR_GALAXIES), rng.uniform(.72, .95, FAR_GALAXIES), rng.uniform(.5, .9, FAR_GALAXIES)], -1)
    soft = rng.uniform(.6, 2.0, FAR_GALAXIES)
    return np.concatenate([direction, -np.ones((FAR_GALAXIES, 1)), light, soft[:, None]], -1).astype(np.float32)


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


# ------------------------------------------------------------------ ringed planet

def noise1d(count, seed, beta=1.6, low=2):
    """Smooth 1D noise with unit variance from a power-law spectrum."""
    rng = np.random.default_rng(seed)
    k = np.fft.rfftfreq(count) * count
    amplitude = np.where(k >= low, np.power(np.maximum(k, 1), -beta / 2), 0)
    field = np.fft.irfft(amplitude * np.exp(2j * math.pi * rng.random(k.size)), count)
    return (field / field.std()).astype(np.float32)


def giant_surface(rc, seed=11):
    """Reflectance of the ringed gas giant by longitude and latitude (row 0 is the south pole)."""
    width, height = PLANET
    lat = np.linspace(-90, 90, height)
    # Bands: slow tone steps plus thin stripes, a little different north and south.
    tone = np.interp(lat, np.linspace(-90, 90, 4096), noise1d(4096, seed, 2.2, 5)[:4096])
    stripes = np.interp(lat, np.linspace(-90, 90, 4096), noise1d(4096, seed + 1, 1.2, 30)[:4096])
    band = np.tanh(1.3 * tone) + .18 * stripes
    shear = np.abs(np.gradient(band, lat))
    shear = shear / np.percentile(shear, 95)
    # Waves and eddies bend the band edges; the eddies are stronger where neighbouring bands shear.
    waves = rc.fractal_noise((height, width), seed + 2, beta=2.8, stretch=(1.0, 1 / 7), low=3)
    eddies = rc.fractal_noise((height, width), seed + 3, beta=2.1, stretch=(1.0, 1 / 2.5), low=20)
    shift = (.55 * waves + .30 * eddies) * (.25 + .9 * np.clip(shear, 0, 1.5))[:, None]
    shift *= np.cos(np.radians(lat))[:, None] ** .5
    value = np.interp((lat[:, None] + shift).ravel(), lat, band).reshape(height, width)
    grain = rc.fractal_noise((height, width), seed + 4, beta=1.8, stretch=(1.0, 1 / 4), low=40)
    value = value + .05 * grain
    # Colour: cream at the equator, butterscotch at mid latitudes, grey-blue haze toward the poles.
    cream, tan, brown, polar = (np.array(c) for c in ((.80, .70, .50), (.66, .53, .34), (.50, .38, .24), (.42, .46, .50)))
    a = np.abs(lat)[:, None] / 90
    base = cream * (1 - a ** 1.4)[..., None] + tan * (a ** 1.4)[..., None]
    pole = np.clip((a - .68) / .25, 0, 1)[..., None] ** 1.5
    base = base * (1 - .75 * pole) + polar * .75 * pole
    dark = np.clip(-value, 0, 1.6)[..., None]
    bright = np.clip(value, 0, 1.6)[..., None]
    colour = base * (1 - .20 * dark) + (brown - base) * .16 * dark + .07 * bright * (1 - pole)
    return np.clip(colour, 0, 1).astype(np.float32)


def ring_profile(seed=5):
    """The rings by radius, with the radii of the rings of Saturn: rgb reflectance and optical depth / 4 (C ring, B ring, Cassini Division, A ring, F ring)."""
    count, inner, outer = RINGS, RING_IN, RING_OUT
    r = np.linspace(inner, outer, count)
    fine = noise1d(count, seed, 1.0, 24)
    mid = noise1d(count, seed + 1, 1.8, 6)
    step = lambda edge, width=.0015: np.clip((r - edge) / width, 0, 1)
    band = lambda a, b, width=.0015: step(a, width) * (1 - step(b, width))
    depth = np.zeros(count)
    # C ring: thin sheet with plateaus.
    c_ring = band(1.239, 1.527, .004)
    plateaus = sum(band(x, x + w) for x, w in ((1.262, .004), (1.283, .003), (1.314, .005), (1.365, .004), (1.402, .006),
                                                (1.437, .004), (1.468, .005), (1.489, .003)))
    depth += c_ring * (.07 + .05 * (r - 1.239) / .29 + .22 * plateaus) * (1 + .25 * fine)
    # B ring: dense, with strong irregular structure.
    b_ring = band(1.527, 1.951)
    core = .9 + 1.5 * np.clip((r - 1.60) / .12, 0, 1) + .8 * np.clip((r - 1.73) / .1, 0, 1)
    depth += b_ring * np.clip(core * (1 + .42 * mid + .25 * fine), .25, 4)
    # Cassini Division: nearly clear, with the Huygens gap and ringlets.
    cassini = band(1.951, 2.027)
    depth += cassini * (.06 + .05 * np.clip(fine, -1, 2)) * (1 - band(1.951, 1.9585, .0006)) + .1 * band(1.9665, 1.9695, .0005) + .09 * band(2.0, 2.008, .0008)
    # A ring: medium, with the Encke and Keeler gaps and density waves near the outer edge.
    a_ring = band(2.027, 2.269, .0012)
    waves = .10 * np.sin((r - 2.027) ** 2 * 5200) * np.clip((r - 2.12) / .1, 0, 1)
    depth += a_ring * (.72 - .22 * (r - 2.027) / .24 + waves) * (1 + .12 * fine) * (1 - band(2.2125, 2.2180, .0004)) * (1 - band(2.2640, 2.2655, .0003))
    # F ring: one narrow strand.
    depth += .35 * np.exp(-.5 * ((r - 2.3265) / .0014) ** 2)
    depth = np.clip(depth, 0, 4)
    bright, grey, dirty = np.array((.84, .78, .66)), np.array((.78, .74, .66)), np.array((.46, .42, .36))
    colour = (bright * b_ring[:, None] + grey * (a_ring + .35 * np.exp(-.5 * ((r - 2.3265) / .003) ** 2))[:, None]
              + dirty * (c_ring + cassini)[:, None])
    colour = np.where(colour.sum(axis=1, keepdims=True) > 0, colour, grey)
    colour = colour * (1 + .05 * mid[:, None])
    return np.concatenate([np.clip(colour, 0, 1), (depth / 4)[:, None]], axis=1).astype(np.float32)


def moon_surface(rc, seed=31, tone=(.55, .53, .50)):
    """A grey cratered moon: highlands, darker plains and small craters."""
    width, height = MOON
    plains = rc.fractal_noise((height, width), seed, beta=2.6, stretch=(1.0, 1.0), low=2)
    rough = rc.fractal_noise((height, width), seed + 1, beta=1.6, stretch=(1.0, 1.0), low=12)
    value = .78 + .16 * np.tanh(1.4 * plains) + .07 * rough
    return np.clip(value[..., None] * np.array(tone), 0, 1).astype(np.float32)


def coded(values):
    """Reflectance or depth in 0..1 as bytes on a square-root scale: the shaders square the texel."""
    return np.clip(np.round(np.sqrt(np.clip(values, 0, 1)) * 255), 0, 255).astype(np.uint8)


# ------------------------------------------------------------------ nebula

def cloud_volume(seed=3, beta=3.7):
    """Three channels of tiling 3D cloud noise in 0..1 (mean 0.5), from a power-law spectrum."""
    size = CLOUDS
    rng = np.random.default_rng(seed)
    k = np.fft.fftfreq(size) * size
    kk = np.sqrt(k[:, None, None] ** 2 + k[None, :, None] ** 2 + k[None, None, :] ** 2)
    amplitude = np.where(kk >= 1, np.power(np.maximum(kk, 1), -beta / 2), 0)
    out = np.zeros((size, size, size, 3), np.float32)
    for channel in range(3):
        field = np.fft.ifftn(amplitude * np.exp(2j * math.pi * rng.random((size, size, size)))).real
        field = field / field.std()
        out[..., channel] = np.clip(.5 + field / 5.2, 0, 1)
    return out


def sample3(volume, q):
    """The tiling cloud noise at texture coordinates ``q`` (N x 3: x, y, z), blended from the 8 nearest samples.

    The same values as a GL texture with repeat and linear filter; the volume is indexed [z, y, x].
    """
    size = volume.shape[0]
    x = q * size - .5
    low = np.floor(x).astype(np.int64)
    f = (x - low).astype(np.float32)
    high = (low + 1) % size
    low %= size
    out = np.zeros((len(q), volume.shape[3]), np.float32)
    for iz, wz in ((low[:, 2], 1 - f[:, 2]), (high[:, 2], f[:, 2])):
        for iy, wy in ((low[:, 1], 1 - f[:, 1]), (high[:, 1], f[:, 1])):
            for ix, wx in ((low[:, 0], 1 - f[:, 0]), (high[:, 0], f[:, 0])):
                out += (wz * wy * wx)[:, None] * volume[iz, iy, ix]
    return out


def smoothstep(low, high, value):
    t = np.clip((value - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def nebula_density(volume, p):
    """Gas density of the nebula at ``p`` (N x 3, nebula radii) without the fine filaments: ``density(p, false)`` of nebula.glsl."""
    q = p + NEBULA_SEED
    q2 = q + .95 * (sample3(volume, q * .19) - .5)
    shape = (.56 * sample3(volume, q2 * .43)[:, 0] + .28 * sample3(volume, q2 * 1.19 + .37)[:, 1] - .42) * 1.19
    r = np.linalg.norm(p * np.array((1.0, 1.18, 1.08), np.float32), axis=1)
    body = 1 - smoothstep(.30, 1.0, r)
    hollow = smoothstep(.07, .40, np.linalg.norm((p - np.array(NEBULA_STAR, np.float32)) * np.array((1.0, .8, 1.0), np.float32), axis=1) + .25 * shape)
    lumpy = r * (1 + .9 * (sample3(volume, q * .27 + .19)[:, 1] - .5))
    d = shape * 5.2 + body * 1.5 - .95 - 2.4 * smoothstep(.50, .95, lumpy) - 3.0 * smoothstep(.80, 1.0, r)
    clump = smoothstep(.52, .66, sample3(volume, q * .33 + .71)[:, 2])
    return np.clip(d, 0, 1.5) * (1 + 2.6 * clump) * hollow * (1 - smoothstep(.95, 1.05, r))


def nebula_column(volume):
    """Gas column from each place of the column cube to the star group: the ultraviolet light of the stars dims along that line."""
    span = ((np.arange(NEBULA, dtype=np.float32) + .5) / NEBULA * 2 - 1) * NEBULA_HALF
    star = np.array(NEBULA_STAR, np.float32)
    out = np.zeros((NEBULA, NEBULA, NEBULA), np.float32)
    for iz, z in enumerate(span):                                 # one slice at a time keeps the memory small
        y, x = np.meshgrid(span, span, indexing="ij")
        p = np.stack([x.ravel(), y.ravel(), np.full(x.size, z, np.float32)], -1)
        to_star = star - p
        column = sum(nebula_density(volume, p + to_star * ((j + .5) / 5)) for j in range(5))
        out[iz] = (column * np.linalg.norm(to_star, axis=1) / 5).reshape(NEBULA, NEBULA)
    return out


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


def header(catalogue, members, centre, cells, pad, glyph_scale, rings):
    star_count = len(catalogue)
    member_rows = ",\n".join("  {" + ", ".join(f"{v!r}f" for v in row.tolist()) + "}" for row in catalogue[:CLUSTER_BRIGHT])
    centre_text = ", ".join(f"{float(np.float32(v))!r}f" for v in centre)
    # The catalogue star of the red supergiant: the star nearest to that place on the sky.
    ra, dec = np.radians(SUPERGIANT)
    toward = np.array([np.cos(dec) * np.cos(ra), np.cos(dec) * np.sin(ra), np.sin(dec)])
    giant = int(np.argmax(catalogue[:, :3] @ toward / np.linalg.norm(catalogue[:, :3], axis=1)))
    giant_place = ", ".join(f"{v!r}f" for v in catalogue[giant, :3].tolist())
    rows = ",\n".join(f"  {{'{c}', {s}, {x}, {y}, {w}, {h}, {a:.4f}f}}" for c, s, x, y, w, h, a in cells)
    # Mean optical depth of the rings in RING_DEPTH steps from RING_IN to RING_OUT.
    depth = (rings[:, 3] * 4).reshape(RING_DEPTH, -1).mean(axis=1)
    depth_rows = ",\n".join("  " + ", ".join(f"{v:.4f}f" for v in depth[n:n + 16]) for n in range(0, RING_DEPTH, 16))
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
// The red supergiant that the flight visits: row in the star file, and the place of that row in parsecs.
inline constexpr int Supergiant = {giant};
inline constexpr float SupergiantPlace[3] = {{{giant_place}}};
// The star cluster that the flight visits: the centre in parsecs, the count of members (the first rows of the star
// file), and a copy of the brightest rows (place in parsecs, light at 10 parsecs, colour). These members light the
// dust of the cluster.
inline constexpr float ClusterCentre[3] = {{{centre_text}}};
inline constexpr int ClusterMembers = {members}, ClusterBright = {CLUSTER_BRIGHT};
inline constexpr float ClusterStars[{CLUSTER_BRIGHT}][7] = {{
{member_rows}
}};
inline constexpr int PlanetWidth = {PLANET[0]}, PlanetHeight = {PLANET[1]}, RingCount = {RINGS}, MoonWidth = {MOON[0]}, MoonHeight = {MOON[1]};
inline constexpr float PlanetPolar = {PLANET_POLAR:.3f}f, RingInner = {RING_IN:.2f}f, RingOuter = {RING_OUT:.2f}f;   // planet radii
// The top view of the galaxy: samples per edge, the place of the Sun in the picture (from the left, from the top;
// the centre of the galaxy lies above the Sun), the width of the picture in kiloparsecs. The count of far galaxies.
inline constexpr int GalaxyMap = {GALAXY_MAP}, FarGalaxies = {FAR_GALAXIES};
inline constexpr float GalaxySun[2] = {{{GALAXY_SUN[0]}f, {GALAXY_SUN[1]}f}}, GalaxyWidth = {GALAXY_WIDTH}f;
inline constexpr int CloudSize = {CLOUDS}, NebulaSize = {NEBULA};
// The nebula, in nebula radii: half size of the column cube, place of the star group, offset into the cloud noise,
// and the gas column of column texel 255.
inline constexpr float NebulaHalf = {NEBULA_HALF:.2f}f, NebulaStar[3] = {{{NEBULA_STAR[0]:.2f}f, {NEBULA_STAR[1]:.2f}f, {NEBULA_STAR[2]:.2f}f}};
inline constexpr float NebulaSeed = {NEBULA_SEED:.1f}f, ColumnMax = {COLUMN_MAX:.1f}f;
// Optical depth of the rings in even steps from RingInner to RingOuter.
inline constexpr float RingDepth[{RING_DEPTH}] = {{
{depth_rows}
}};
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
    parser.add_argument("--only", nargs="*", default=[], help="stars, sky, gas, planet, nebula, galaxy, glyphs")
    args = parser.parse_args()
    sys.path.insert(0, str(args.cosmos))
    import render_cosmos as rc
    wanted = lambda name: not args.only or name in args.only
    OUT.mkdir(parents=True, exist_ok=True)
    catalogue, members, centre = stars(args.data / "hipparcos.tsv")
    atlas, cells, pad, glyph_scale = glyphs()
    if wanted("stars"):
        write("stars.bin", (len(catalogue), 7, 0), catalogue)
    if wanted("glyphs"):
        write("glyphs.bin", (atlas.shape[1], atlas.shape[0], 1), atlas)
    if wanted("sky"):
        write("sky.bin", (FACE, FACE, 3), sky_cube(rc, args.data / "milkyway_2020_4k.exr"))
    if wanted("gas"):
        write("noise.bin", (NOISE[0], NOISE[1], 1), gas_texture(rc))
    rings = ring_profile()
    if wanted("planet"):
        write("planet.bin", (PLANET[0], PLANET[1], 3), coded(giant_surface(rc)))
        write("rings.bin", (RINGS, 1, 4), coded(rings))
        write("moon.bin", (MOON[0], MOON[1], 3), coded(moon_surface(rc)))
    if wanted("nebula"):
        volume = cloud_volume()
        write("clouds.bin", (CLOUDS, CLOUDS, 3), np.clip(np.round(volume * 255), 0, 255).astype(np.uint8))
        # The column comes from the bytes of the noise, as the shaders read them.
        write("nebula.bin", (NEBULA, NEBULA, 1), coded(nebula_column(np.round(volume * 255).astype(np.float32) / 255) / COLUMN_MAX))
    if wanted("galaxy"):
        top = Image.open(args.data / "milkyway_top.jpg").convert("RGB").resize((GALAXY_MAP, GALAXY_MAP), Image.LANCZOS)
        write("galaxy.bin", (GALAXY_MAP, GALAXY_MAP, 3), np.asarray(top))
        write("galaxies.bin", (FAR_GALAXIES, 8, 0), far_galaxies())
    (ROOT / "src").mkdir(exist_ok=True)
    (ROOT / "src/Baked.h").write_text(header(catalogue, members, centre, cells, pad, glyph_scale, rings))
    print("stars", len(catalogue), "glyphs", len(cells))


if __name__ == "__main__":
    main()
