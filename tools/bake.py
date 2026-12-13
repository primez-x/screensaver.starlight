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
  https://www.spitzer.caltech.edu/image/ssc2008-10a1-the-milky-way-galaxy, 3000 pixels square), and
  ``jupiter_cassini.tif`` (Cassini global colour map of Jupiter PIA07782, NASA/JPL/Space Science Institute,
  https://science.nasa.gov/photojournal/cassinis-best-maps-of-jupiter-cylindrical-map, 3601 x 1801 pixels).

The light paths round the hole are not baked: ``src/Paths.cpp`` computes them for the camera of each frame.
"""

import argparse
import math
from pathlib import Path
import struct
import sys
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "resources/data"
MAGIC = 0x32444C53                     # "SLD2"

FOV = math.radians(60.0)               # horizontal field of view
FOCAL = 960 / math.tan(FOV / 2)        # pixels per radian at 1920 x 1080
R_IN, R_OUT = 6.0, 32.0                # disk edges in hole masses
GEO_WIDTH, GEO_HEIGHT = 256, 256       # universal Schwarzschild geodesic table (b_coord, phi_coord) -> 1 / radius
GEO_MAX_B, GEO_B_SCALE = 36.0, 10.0    # impact parameter range [0, GEO_MAX_B] mapped smoothly by b / (b + GEO_B_SCALE)
GEO_PHI_AMP, GEO_PHI_SOFT = 2.65, 12.0 # smooth phase scale phi_scale(b) = amp * b / sqrt(b^2 + soft)
NOISE = (4096, 512)
NOISE_GAIN = 8.0                       # texture value t decodes to NOISE_GAIN * t * t
FACE = 1024
CORE_FACE = 512
CORE_FIELD, CORE_BRIGHT = 98304, 12288
CORE_STARS = CORE_FIELD + CORE_BRIGHT
SKY_MAX = 0.32                         # display value of sky texel 255
SKY_FLOOR, SKY_CURVE, SKY_GAIN = 0.055, 1.25, 0.075
STAR_GAIN = 30.0 / (2 * math.pi)       # peak pixel light of a V = 2 star
PLANET = (2048, 1024)                  # surface map of the ringed planet
JUPITER_GAIN = 1.3                     # Cassini map reflectance to the geometric albedo of Jupiter (0.5)
JUPITER_BALANCE = (1.18, 1.02, 0.88)   # linear rgb gains, an artistic choice: cream zones in place of the blue zones of the map
PLANET_POLAR = 0.902                   # polar radius of the planet in equatorial radii (Saturn)
RINGS = 4096                           # samples of the ring profile
RING_IN, RING_OUT = 1.20, 2.36         # ends of the ring profile in planet radii
RING_DEPTH = 256                       # samples of the ring depth in Baked.h, for the light of the star behind the rings
MOON = (1024, 512)                     # surface map of a moon
CLOUDS = 128                           # samples per edge of the tiling cloud noise
BRICK_GRID = 32                        # 32^3 sparse brick indirection grid (256^3 logical voxels)
BRICK_SIZE = 8                         # logical voxels per brick edge
BRICK_PAD = 9                          # vertex-centered padded voxels per brick edge (seamless trilinear)
NEBULA_HALF = 1.08                     # half size of the nebula cube in nebula radii
NEBULA_STAR = (0.05, -0.02, 0.06)      # place of the star group in nebula radii
NEBULA_SEED = 0.0                      # offset into the cloud noise
NEBULA_POWER = 1.0                     # ultraviolet power of the star group
NEBULA_PALETTE = ((1.0, 0.15, 0.20), (0.08, 0.72, 0.70), (1.0, 0.22, 0.10))  # H, O, fronts
NEBULA_SHINE = (0.35, 0.50, 1.0)       # reflected starlight tint
NEBULA_EXT_MAX = 5.4                   # upper bound on linear dust extinction per unit length
NEBULA_SCALE_BIAS = 160.0              # log2 scale bias: scale = exp2((code - 160) / 16)
NEBULA_SCALE_STEP = 16.0
NEBULA_SLOTS = (16, 16, 12)            # atlas brick grid (AX, AY, AZ): 3,072 slots for 2,841 occupied bricks
CLUSTER_HALF = 1.0                     # half size of the cluster dust cube in cluster radii
CLUSTER_FIBRES = 0.93                  # strength of the fibre stretch along the cluster dust filaments
CLUSTER_SEED = 0.37                    # offset into the cloud noise for the cluster dust
CLUSTER_SLOTS = (20, 20, 19)           # atlas brick grid (AX, AY, AZ): 7,600 slots for 7,407 occupied bricks
SUPERGIANT = (88.7929, 7.4071)         # ICRS place on the sky of the red supergiant that the flight visits (Betelgeuse)
# The star cluster that the flight visits, the Pleiades: place on the sky, distance in parsecs, the window on the sky in
# degrees and the parallax range in milliarcseconds that select the members of the catalogue.
CLUSTER = dict(ra=56.75, dec=24.12, distance=135.0, window=2.0, parallax=(5.5, 11.5))
CLUSTER_DEPTH = 1.3                    # scatter of the members along the line of sight in parsecs: the size of the cluster
CLUSTER_MODEL = 260                    # model members: the faint stars of the cluster that the catalogue does not hold
CLUSTER_BRIGHT = 12                    # brightest members in Baked.h: these light the dust and show a glare
FAR_STAR = 1500.0                      # parsecs: the place of a star without a usable distance
# Model field stars along the far flights: solar-neighbourhood luminosity law, galactic plane thinning, 0.5 pc flight clearance.
MODEL_LIMIT = 8.6                      # faintest apparent magnitude from the flight route
MODEL_MAX_REACH = 900.0                # parsecs from the route
MODEL_CLEARANCE = 0.5                  # parsecs kept clear of every flight segment
GALAXY_POLE = np.array([-0.8676661, -0.1980764, 0.4559838], dtype=np.float64)
NEAR_BOUND = 520.0                     # parsecs: stars inside form a 4x4x4 spatial grid; stars beyond form 54 sky tiles
# The top view of the galaxy: samples per edge; the place of the Sun in the picture (from the left, from the top;
# longitude 0 points up); the width of the picture in kiloparsecs.
GALAXY_MAP = 2048
GALAXY_SUN = (0.5, 0.6903)
GALAXY_WIDTH = 40.8
FAR_GALAXIES = 900                     # faint smudges at infinity: the far galaxies of the deep sky
GALAXY_DENSE, GALAXY_ARMS = 192, 512   # places for the music lights: the bar with the inner arms, the arm ridges
MONTHS = ("JANUARY", "FEBRUARY", "MARCH", "APRIL", "MAY", "JUNE", "JULY",
          "AUGUST", "SEPTEMBER", "OCTOBER", "NOVEMBER", "DECEMBER")


def paeth_filter(arr):
    """Apply lossless PNG-style Paeth row prediction to a uint8 array of shape (rows, cols, channels)."""
    a = arr.astype(np.int16)
    left = np.zeros_like(a)
    left[:, 1:, :] = a[:, :-1, :]
    up = np.zeros_like(a)
    up[1:, :, :] = a[:-1, :, :]
    ul = np.zeros_like(a)
    ul[1:, 1:, :] = a[:-1, :-1, :]
    p = left + up - ul
    pa, pb, pc = np.abs(p - left), np.abs(p - up), np.abs(p - ul)
    pred = np.where((pa <= pb) & (pa <= pc), left, np.where(pb <= pc, up, ul))
    return ((a - pred) & 0xFF).astype(np.uint8)


def write(name, header, *arrays, paeth_shape=None):
    """One data file (SLD2): magic, three header integers, compression flags, then lossless payload.

    flags & 1: zlib compressed; flags & 2: Paeth row-filtered (row width header[0], channels header[2]).
    """
    raw = b"".join(np.ascontiguousarray(array).tobytes() for array in arrays)
    candidates = [(0, raw), (1, zlib.compress(raw, 9))]
    if paeth_shape is not None:
        arr = np.frombuffer(raw, dtype=np.uint8).reshape(paeth_shape)
        candidates.append((3, zlib.compress(paeth_filter(arr).tobytes(), 9)))
    flags, payload = min(candidates, key=lambda item: len(item[1]))
    path = OUT / name
    with open(path, "wb") as handle:
        handle.write(struct.pack("<5I", MAGIC, header[0], header[1], header[2], flags))
        handle.write(payload)
    print("wrote", path, path.stat().st_size, f"(raw {len(raw)}, flags {flags})")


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


def _from_sky(ra_deg, dec_deg):
    ra, dec = math.radians(ra_deg), math.radians(dec_deg)
    return np.array([math.cos(dec) * math.cos(ra), math.cos(dec) * math.sin(ra), math.sin(dec)], dtype=np.float64)


def _model_route_stars(segments, seed=4):
    """Model field stars along the flight segments: solar-neighbourhood luminosity function and galactic thinning."""
    rng = np.random.default_rng(seed)
    endpoints = np.array([pt for seg in segments for pt in seg], dtype=np.float64)
    density = {-3: 5e-7, -2: 2e-6, -1: 1e-5, 0: 6e-5, 1: 2.5e-4, 2: 5e-4, 3: 1e-3, 4: 2e-3, 5: 3e-3, 6: 4e-3, 7: 3e-3, 8: 4e-3}
    out = []
    for mag, per_vol in density.items():
        reach = min(10.0 ** ((MODEL_LIMIT - mag + 5.0) / 5.0), MODEL_MAX_REACH)
        low, high = endpoints.min(axis=0) - reach, endpoints.max(axis=0) + reach
        count = rng.poisson(per_vol * float(np.prod(high - low)))
        if count == 0:
            continue
        place = rng.uniform(low, high, (count, 3))
        min_d2 = np.full(count, np.inf)
        for a, b in segments:
            ab = b - a
            length = float(np.linalg.norm(ab))
            axis = ab / length
            along = np.clip((place - a) @ axis, 0.0, length)
            d2 = ((place - (a + along[:, None] * axis)) ** 2).sum(axis=1)
            min_d2 = np.minimum(min_d2, d2)
        near = (min_d2 < reach * reach) & (min_d2 >= MODEL_CLEARANCE * MODEL_CLEARANCE)
        thin = rng.random(count) < np.exp(-np.abs(place @ GALAXY_POLE) / 160.0)
        absolute = mag + rng.uniform(-0.5, 0.5, count)
        from_sun = absolute + 5.0 * np.log10(np.maximum(np.linalg.norm(place, axis=1), 1e-3) / 10.0)
        keep = near & thin & (from_sun > 9.5)
        place, absolute = place[keep], absolute[keep]
        if len(place) == 0:
            continue
        bv = np.interp(absolute, [-3, -1, 0, 1, 2, 3, 4, 5, 6, 8], [-.22, -.12, 0, .12, .3, .42, .55, .68, .85, 1.25]) + rng.normal(0, .05, len(absolute))
        giant = (absolute < 1.6) & (rng.random(len(absolute)) < 0.4)
        bv = np.where(giant, rng.normal(1.15, 0.15, len(absolute)), bv)
        light = STAR_GAIN * np.power(10.0, -0.4 * (absolute - 2.0))
        out.append(np.concatenate([place, light[:, None], colour_of(bv)], axis=1))
    return np.concatenate(out).astype(np.float32) if out else np.zeros((0, 7), np.float32)


def _bucket_id(positions):
    """Assign each non-cluster star to a conservative spatial cell (0..63 near 4x4x4 grid, 64..117 far 6x3x3 tiles)."""
    pos = positions.astype(np.float64)
    dist = np.linalg.norm(pos, axis=1)
    ids = np.empty(len(pos), dtype=np.int32)
    near = dist <= NEAR_BOUND
    if near.any():
        p = np.clip((pos[near] + NEAR_BOUND) / (2.0 * NEAR_BOUND) * 4.0, 0.0, 3.999999).astype(np.int32)
        ids[near] = p[:, 0] * 16 + p[:, 1] * 4 + p[:, 2]
    far = ~near
    if far.any():
        p = pos[far]
        ap = np.abs(p)
        major = np.argmax(ap, axis=1)
        sign = (p[np.arange(len(p)), major] < 0).astype(np.int32)
        face = major * 2 + sign
        denom = np.maximum(ap[np.arange(len(p)), major], 1e-9)
        u = np.where(major == 0, p[:, 1], np.where(major == 1, p[:, 0], p[:, 0])) / denom
        v = np.where(major == 0, p[:, 2], np.where(major == 1, p[:, 2], p[:, 1])) / denom
        iu = np.clip((u + 1.0) * 1.5, 0.0, 2.999999).astype(np.int32)
        iv = np.clip((v + 1.0) * 1.5, 0.0, 2.999999).astype(np.int32)
        ids[far] = 64 + face * 9 + iu * 3 + iv
    return ids


def pack_stars(stars_f32):
    """Pack (x, y, z, L10, r, g, b) into 24-byte aligned GPU vertices: 4 float32 + 4 uint16 normalized RGB."""
    dtype = np.dtype([("place", "<4f4"), ("rgb", "<4u2")])
    packed = np.zeros(len(stars_f32), dtype=dtype)
    packed["place"] = stars_f32[:, :4]
    packed["rgb"][:, :3] = np.clip(np.round(stars_f32[:, 4:7] * 65535.0), 0, 65535).astype(np.uint16)
    return packed


def stars(path):
    """The stars of the flight: Hipparcos catalogue, Pleiades model members, and model route field stars.

    Bucket 0 holds all Pleiades members (brightest first, always drawn in Quiet sky). Remaining stars sit in
    conservative world-space spatial buckets sorted by peak apparent brightness along the route, with each bucket
    recording the exact count belonging to the global top-25% Quiet sky set.

    Returns (stars_f32, packed_u8, cluster_count, cluster_centre, supergiant_row, buckets).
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
    ra_c, dec_c = np.radians(CLUSTER["ra"]), np.radians(CLUSTER["dec"])
    toward = np.array([np.cos(dec_c) * np.cos(ra_c), np.cos(dec_c) * np.sin(ra_c), np.sin(dec_c)])
    centre = toward * CLUSTER["distance"]
    low, high = (1000 / v for v in CLUSTER["parallax"][::-1])
    member = (np.degrees(np.arccos(np.clip(direction @ toward, -1, 1))) < CLUSTER["window"]) & (distance > low) & (distance < high)
    depth = CLUSTER["distance"] + rng.normal(0, CLUSTER_DEPTH, int(member.sum()))
    light[member] *= (depth / distance[member]) ** 2
    distance[member] = depth
    field = np.concatenate([direction * distance[:, None], light[:, None], colour_of(data[:, 3])], -1).astype(np.float32)
    # Identify the catalogue Betelgeuse row before adding model stars.
    giant_dir = _from_sky(*SUPERGIANT)
    non_member_idx = np.flatnonzero(~member)
    giant_in_field = int(non_member_idx[np.argmax(direction[non_member_idx] @ giant_dir)])
    giant_place = field[giant_in_field, :3].copy()
    # Model cluster members.
    place = rng.normal(0, 1.0, (CLUSTER_MODEL, 3)) * (1.7 / np.sqrt(np.maximum(rng.random(CLUSTER_MODEL) ** (-2 / 3) - 1, .05)))[:, None]
    place = centre + np.clip(place, -9, 9)
    absolute = rng.uniform(3.8, 9.5, CLUSTER_MODEL)
    bv = np.interp(absolute, [3, 4, 5, 6, 8, 10], [.42, .55, .68, .85, 1.25, 1.5]) + rng.normal(0, .05, CLUSTER_MODEL)
    model_cluster = np.concatenate([place, (STAR_GAIN * np.power(10.0, -.4 * (absolute - 2.0)))[:, None], colour_of(bv)], -1).astype(np.float32)
    print("cluster members", int(member.sum()), "model members", CLUSTER_MODEL)
    members = np.concatenate([field[member], model_cluster])
    members = members[np.argsort(-members[:, 3], kind="stable")]
    # The local flight ends above Orion. The central field has a separate origin and brightness scale.
    sun = np.zeros(3, dtype=np.float64)
    nebula_p = _from_sky(83.82, -5.39) * 410.0
    proxima = _from_sky(217.429, -62.680) * 1.301
    route_pts = [sun, proxima, centre, giant_place.astype(np.float64), nebula_p, nebula_p + 700 * GALAXY_POLE]
    segments = list(zip(route_pts, route_pts[1:]))
    model_route = _model_route_stars(segments, seed=4)
    print("model route stars", len(model_route))
    others = np.concatenate([field[~member], model_route], axis=0)
    # Compute peak apparent light along the route so Quiet sky stays balanced across the whole hour.
    for a, b in segments:
        for frac in (0.25, 0.5, 0.75):
            route_pts.append(a + (b - a) * frac)
    pos_o = others[:, :3].astype(np.float64)
    l10_o = others[:, 3].astype(np.float64)
    route_peak = np.zeros(len(others), dtype=np.float64)
    for rp in route_pts:
        d2 = np.maximum(((pos_o - rp) ** 2).sum(axis=1), 0.25)
        route_peak = np.maximum(route_peak, l10_o / d2)
    quiet_target = len(others) // 4
    quiet_cut = float(np.partition(route_peak, len(others) - quiet_target)[len(others) - quiet_target])
    # Bucket 0: Pleiades cluster members.
    buckets = []
    out_rows = [members]
    m_pos = members[:, :3].astype(np.float64)
    m_c = 0.5 * (m_pos.min(axis=0) + m_pos.max(axis=0))
    m_r = float(np.linalg.norm(m_pos - m_c, axis=1).max())
    buckets.append((0, len(members), len(members), float(m_c[0]), float(m_c[1]), float(m_c[2]), m_r))
    cursor = len(members)
    b_ids = _bucket_id(others[:, :3])
    for bid in sorted(np.unique(b_ids).tolist()):
        idx = np.flatnonzero(b_ids == bid)
        sub_peak = route_peak[idx]
        order = np.argsort(-sub_peak, kind="stable")
        idx = idx[order]
        sub_rows = others[idx]
        sub_pos = sub_rows[:, :3].astype(np.float64)
        bc = 0.5 * (sub_pos.min(axis=0) + sub_pos.max(axis=0))
        br = float(np.linalg.norm(sub_pos - bc, axis=1).max())
        q_count = int((sub_peak[order] >= quiet_cut).sum())
        buckets.append((cursor, len(idx), q_count, float(bc[0]), float(bc[1]), float(bc[2]), br))
        out_rows.append(sub_rows)
        cursor += len(idx)
    final = np.concatenate(out_rows, axis=0).astype(np.float32)
    giant_row = int(np.argmin(((final[len(members):, :3] - giant_place) ** 2).sum(axis=1))) + len(members)
    assert np.linalg.norm(final[giant_row, :3] - giant_place) < 1e-4, "supergiant row mismatch"
    print("star buckets", len(buckets), "total stars", len(final), "quiet stars", sum(b[2] for b in buckets))
    return final, pack_stars(final), len(members), centre, giant_row, buckets


def galaxy_sites(top):
    """Places for the music lights, from the light of the top view: (x, y) in kiloparsecs, galactic axes, the Sun at the origin.

    Dense places follow the light of the bar and the inner arms. Arm places follow the ridges of the
    arms from the end of the bar to the rim. Both lists run from the centre outward.
    """
    srgb = np.asarray(top, dtype=np.float64) / 255
    light = np.where(srgb <= .04045, srgb / 12.92, ((srgb + .055) / 1.055) ** 2.4) @ [.2126, .7152, .0722]
    step = GALAXY_WIDTH / GALAXY_MAP
    v, u = np.mgrid[:GALAXY_MAP, :GALAXY_MAP]
    x = (GALAXY_SUN[1] - (v + .5) / GALAXY_MAP) * GALAXY_WIDTH
    y = (GALAXY_SUN[0] - (u + .5) / GALAXY_MAP) * GALAXY_WIDTH
    radius = np.hypot(x - 8, y)
    wave = np.hypot(np.fft.fftfreq(GALAXY_MAP)[:, None], np.fft.rfftfreq(GALAXY_MAP)[None, :])
    spectrum = np.fft.rfft2(light)
    smooth = lambda kpc: np.fft.irfft2(spectrum * np.exp(-2 * (np.pi * wave * kpc / step) ** 2), light.shape)
    rng = np.random.default_rng(77)

    def pick(weight, count, apart):
        chance = (weight / weight.sum()).ravel()
        found = []
        for index in rng.choice(chance.size, 40 * count, p=chance):
            place = np.array([x.flat[index], y.flat[index]])
            if all(np.hypot(*(place - other)) >= apart for other in found):
                found.append(place)
                if len(found) == count:
                    break
        found = np.array(found)
        assert len(found) == count
        return found[np.argsort(np.hypot(found[:, 0] - 8, found[:, 1]))]

    dense = pick(smooth(.12) * np.exp(-radius / 2.6) * (radius < 9), GALAXY_DENSE, .22)
    arms = pick(np.clip(smooth(.12) - smooth(1.1), 0, None) * np.clip((radius - 3.5) / 3, 0, 1) * (radius < 17.5), GALAXY_ARMS, .3)
    return dense, arms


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


def central_stars():
    """Galactic bulge, nuclear disc, old cluster and young blue stars. All positions relative to Sagittarius A*."""
    rng = np.random.default_rng(428)
    n = CORE_FIELD
    x = _from_sky(266.405, -28.936)
    basis = np.stack([x, np.cross(GALAXY_POLE, x), GALAXY_POLE])
    group = rng.choice(4, n, p=[.20, .23, .48, .09])
    direction = rng.normal(size=(n, 3))
    direction[:, 2] *= np.choose(group, [.49, .23, .85, .14])
    direction /= np.linalg.norm(direction, axis=1)[:, None]
    radius = np.choose(group, [250 + 2400 * rng.random(n), 4 + 245 * rng.random(n)**.7,
                               .03 + 4.5 * rng.random(n)**.65, .004 + .64 * rng.random(n)])
    positions = (direction * radius[:, None]) @ basis
    # Compress apparent luminosity for the display. Keep the inverse-square law as the camera moves.
    flux = np.minimum(56, .018 * (1 + rng.pareto(.90, n))**1.16) * np.choose(group, [.38, .62, 1.0, 1.13])
    bv = rng.normal(np.choose(group, [.95, .82, .72, -.15]), np.choose(group, [.33, .36, .46, .13]))
    bv[rng.random(n) < .08] = -.2
    # The inner cluster surrounds the camera even above the narrow disc of young stars.
    # A separate seed keeps the same bulge and cluster as the bright population changes.
    rng = np.random.default_rng(429)
    inner = rng.normal(size=(CORE_BRIGHT, 3))
    distance = .01 + .72 * rng.random(CORE_BRIGHT)**.75
    inner *= (distance / np.linalg.norm(inner, axis=1))[:, None]
    bright = np.minimum(32, rng.lognormal(1, 1.25, CORE_BRIGHT))
    tint = np.where(rng.random(CORE_BRIGHT) < .30, rng.normal(-.10, .14, CORE_BRIGHT), rng.normal(.78, .41, CORE_BRIGHT))
    flux = np.concatenate([flux, bright])
    radius = np.concatenate([radius, distance])
    rows = np.column_stack([np.vstack([positions, inner]), flux * (radius / 10)**2, colour_of(np.concatenate([bv, tint]))])
    return pack_stars(rows[np.argsort(-flux)])


def central_sky():
    """Unresolved bulge light and dust. Sample one continuous noise volume across all six cube faces."""
    rng = np.random.default_rng(7001)
    volume = rng.normal(size=(64, 64, 64)).astype(np.float32)

    def field(x, y, z, octaves, decay):
        result, amplitude = 0, 1
        for _ in range(octaves):
            i, j, k = (np.floor(a).astype(np.int32) for a in (x, y, z))
            u, v, w = (f*f*(3-2*f) for f in (x-i, y-j, z-k))
            def plane(level):
                def row(r):
                    return (1-u)*volume[level & 63, r & 63, i & 63] + u*volume[level & 63, r & 63, (i+1) & 63]
                return (1-v)*row(j) + v*row(j+1)
            result += amplitude * ((1-w)*plane(k) + w*plane(k+1))
            x, y, z = (2.04*(.64*x-.48*y+.6*z)+1, 2.04*(.6*x+.8*y)+7, 2.04*(-.48*x+.36*y+.8*z)+19)
            amplitude *= decay
        return result

    def gaussian(u):
        return np.exp(-.5*u*u)

    xaxis = _from_sky(266.405, -28.936)
    basis = np.stack([xaxis, np.cross(GALAXY_POLE, xaxis), GALAXY_POLE])
    span = (np.arange(CORE_FACE) + .5) / CORE_FACE * 2 - 1
    s, t = np.meshgrid(span, span)
    one, norm = np.ones_like(s), np.sqrt(1+s*s+t*t)
    for face in ((one, -t, -s), (-one, -t, s), (s, one, t), (s, -one, -t), (s, -t, one), (-s, -t, -one)):
        x, y, z = np.einsum("ij,jhw->ihw", basis, np.stack(face)) / norm
        cloud = field(4.7*x+7, 4.7*y, 6*z, 7, .68)
        warp = field(3*x+19, 3*y, 5*z, 6, .56)
        h = z + .062*warp + .024*cloud
        frost = field(18*x+3, 18*y+22, 28*h, 5, .74)
        fine = field(59*x, 59*y, 60*z, 3, .67)
        thread = field(9*x, 9*y+17, 28*h+9, 6, .67)
        lane = gaussian(h/.054)*np.exp(.53*thread) + .43*gaussian((h-.13+.022*frost)/.034)*np.exp(.46*frost)
        depth = lane*2.3 + .38*gaussian(h/.31)*np.exp(.85*thread)
        warm = (.006 + .163*gaussian((z+.032*warp)/.183) + .048*gaussian(z/.44))*np.exp(.33*cloud+.128*frost+.125*fine)
        blue = .046*gaussian((z+.15+.035*warp)/.083)*np.exp(.5*frost+.23*fine)
        edge = .028*gaussian((h-.006)/.09)*np.exp(.7*thread+.17*fine)
        glow = (warm[..., None]*[1, .82, .63] + blue[..., None]*[.47, .75, 1])*np.exp(-depth[..., None]*[.76, .98, 1.2])
        glow += (edge*np.exp(-.47*depth))[..., None]*[1, .51, .28]
        yield np.clip(np.round((glow-.024)*255/SKY_MAX), 0, 255).astype(np.uint8)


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
    # The gas turns toward lower azimuth (the flow phases in Scene.cpp), so a trailing arm gains azimuth outward.
    column = np.arange(width)[None, :] * (shape[1] / width) - turn[:, None]
    linear = rc.sample(gas, column, np.repeat(row[:, None], width, 1), wrap_x=True)
    return np.clip(np.round(np.sqrt(linear / NOISE_GAIN) * 255), 0, 255).astype(np.uint8)


def geodesic_table():
    """Camera-independent Schwarzschild geodesic table u(xi, eta) as FP16 (GEO_HEIGHT x GEO_WIDTH).

    xi in [0, 1] maps impact parameter b in [0, GEO_MAX_B] via (b / (b + GEO_B_SCALE)) / (max / (max + scale)).
    eta in [0, 1] maps angle from infinity phi in [0, phi_scale(b)], smooth across the critical impact parameter.
    """
    table = np.zeros((GEO_HEIGHT, GEO_WIDTH), np.float32)
    norm_b = GEO_MAX_B / (GEO_MAX_B + GEO_B_SCALE)
    f_ode = lambda x: 3.0 * x * x - x
    for ix in range(GEO_WIDTH):
        xi = ix / (GEO_WIDTH - 1)
        t = xi * norm_b
        b = GEO_B_SCALE * t / (1.0 - t)
        if b < 1e-7:
            table[:, ix] = np.minimum(np.linspace(0.0, GEO_PHI_AMP / math.sqrt(GEO_PHI_SOFT), GEO_HEIGHT), 0.5)
            continue
        ps = GEO_PHI_AMP * b / math.sqrt(b * b + GEO_PHI_SOFT)
        u, v = 0.0, 1.0 / b
        sub = 32
        dh = (ps / (GEO_HEIGHT - 1)) / sub
        capped = False
        for iy in range(1, GEO_HEIGHT):
            for _ in range(sub):
                if not capped:
                    k1u, k1v = v, f_ode(u)
                    k2u, k2v = v + 0.5 * dh * k1v, f_ode(u + 0.5 * dh * k1u)
                    k3u, k3v = v + 0.5 * dh * k2v, f_ode(u + 0.5 * dh * k2u)
                    k4u, k4v = v + dh * k3v, f_ode(u + dh * k3u)
                    u += (dh / 6.0) * (k1u + 2.0 * k2u + 2.0 * k3u + k4u)
                    v += (dh / 6.0) * (k1v + 2.0 * k2v + 2.0 * k3v + k4v)
                    if u > 0.5 or not math.isfinite(u):
                        capped, u = True, 0.5
            table[iy, ix] = min(max(u, 0.0), 0.5)
    return table.astype("<f2")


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


def jupiter_surface(path):
    """The Cassini colour map of Jupiter (PIA07782) as linear reflectance, south row first, longitude -180 eastward.

    The source is planetocentric plate carree, north row first, east to the right, and repeats longitude 180 in the last
    column. Cassini saw nothing poleward of 88 N and 81.7 S, so those rows hold one flat colour. The bake mirrors the
    last observed rows into each cap and fades them to the mean colour of the cap edge, so a pole shows no flat disc.
    Cassini made the colours from a near-infrared and a blue image. JUPITER_BALANCE warms the blue-white zones to
    cream, and a soft shoulder above 0.8 keeps the cloud detail of the brightest zones below full scale.
    """
    srgb = np.asarray(Image.open(path).convert("RGB"), np.float32)[::-1, :-1] / 255
    observed = np.flatnonzero(srgb.std(axis=1).max(axis=1) > 1e-3)
    for edge, pole in ((observed[0], 0), (observed[-1], len(srgb) - 1)):
        rows = abs(edge - pole)
        for k in range(1, rows + 1):
            fade = 1 - k / rows
            mirror = srgb[edge + k if pole == 0 else edge - k]
            srgb[edge - k if pole == 0 else edge + k] = fade * mirror + (1 - fade) * srgb[edge].mean(axis=0)
    linear = np.where(srgb <= .04045, srgb / 12.92, ((srgb + .055) / 1.055) ** 2.4)
    w, h = PLANET
    linear = np.stack([np.asarray(Image.fromarray(linear[..., c], "F").resize((w, h), Image.LANCZOS)) for c in range(3)], axis=-1)
    lit, knee = JUPITER_GAIN * np.array(JUPITER_BALANCE) * linear, .8
    return np.clip(np.where(lit < knee, lit, knee + (1 - knee) * np.tanh((lit - knee) / (1 - knee))), 0, 1)


def rocky_surface(rc):
    """An artist's model of Proxima b. Terrain and clouds have no observational surface map."""
    w, h = PLANET
    relief = rc.fractal_noise((h, w), 62, beta=2.8, low=3)
    terrain = rc.fractal_noise((h, w), 63, beta=2.25, low=21)
    land = np.clip((relief+.2*terrain+.32)*5, 0, 1)[..., None]
    rock = np.clip(.49+.09*relief+.08*terrain, .07, .8)[..., None]*[1,.71,.48]
    floor = land*rock + (1-land)*[.042,.11,.16]
    cloud = rc.fractal_noise((h, w), 64, beta=2.7, stretch=(1,.5), low=6)
    mist = np.clip(.37*cloud+.09*terrain+.10, 0, .9)[..., None]
    return floor*(1-mist) + mist*[1,.94,.86]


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


def _brick_edt(occ):
    """Exact 3-pass separable box-to-box Euclidean distance skip map on BRICK_GRID^3.

    For an empty cell bi, stores floor(dist_cells / BRICK_GRID * 255) where dist_cells is the exact
    minimum distance between unit cube [bi, bi+1]^3 and any occupied unit cube [bj, bj+1]^3.
    Guaranteed never to overshoot into an occupied brick.
    """
    idx = np.arange(BRICK_GRID, dtype=np.int32)
    gap = np.maximum(np.abs(idx[:, None] - idx[None, :]) - 1, 0)
    sq = gap * gap
    dist = np.where(occ, 0, 100000).astype(np.int32)
    dist = (dist[:, :, :, None] + sq[None, None, :, :]).min(axis=2)
    dist = (dist[:, :, None, :] + sq[None, :, :, None]).min(axis=1)
    dist = (dist[:, None, :, :] + sq[:, :, None, None]).min(axis=0)
    return np.clip(np.floor(np.sqrt(dist.astype(np.float64)) / BRICK_GRID * 255.0), 0, 255).astype(np.uint8)


def _nebula_slice(volume, span, z_val):
    """Evaluate exact nebula emission (rgb) and extinction (a) on one 257x257 Z slice."""
    n = len(span)
    y, x = np.meshgrid(span, span, indexing="ij")
    p = np.stack([x.ravel(), y.ravel(), np.full(x.size, z_val, np.float32)], -1)
    r = np.linalg.norm(p * np.array((1.0, 1.18, 1.08), np.float32), axis=1)
    out = np.zeros((p.shape[0], 4), np.float32)
    m0 = r < 1.05
    if not m0.any():
        return out.reshape(n, n, 4)
    idx0 = np.nonzero(m0)[0]
    p0 = p[idx0]
    r0 = r[idx0]
    q0 = p0 + NEBULA_SEED
    q = q0 + 0.95 * (sample3(volume, q0 * 0.19) - 0.5)
    n_coarse = 0.56 * sample3(volume, q * 0.43)[:, 0] + 0.28 * sample3(volume, q * 1.19 + 0.37)[:, 1]
    body = 1.0 - smoothstep(0.30, 1.0, r0)
    lumpy = r0 * (1.0 + 0.9 * (sample3(volume, q0 * 0.27 + 0.19)[:, 1] - 0.5))
    d_base = (n_coarse - 0.5) * 5.2 + body * 1.5 - 0.95 - 2.4 * smoothstep(0.50, 0.95, lumpy) - 3.0 * smoothstep(0.80, 1.0, r0)
    m1 = d_base > -1.04
    if not m1.any():
        return out.reshape(n, n, 4)
    idx1 = idx0[m1]
    p1, r1, q01, q1, nc1, db1 = p0[m1], r0[m1], q0[m1], q[m1], n_coarse[m1], d_base[m1]
    small = sample3(volume, q1 * 3.3 + 0.11)
    crease = 1.0 - np.abs(2.0 * small[:, 1] - 1.0)
    nf1 = 0.12 * small[:, 2] + 0.07 * (crease - 0.6)
    m2 = (db1 + 5.2 * (nf1 + 0.05)) > 0.0
    if not m2.any():
        return out.reshape(n, n, 4)
    idx2 = idx1[m2]
    p2, r2, q02, q2, nc2, db2, nf12 = p1[m2], r1[m2], q01[m2], q1[m2], nc1[m2], db1[m2], nf1[m2]
    nf = nf12 + 0.05 * sample3(volume, q2 * 8.9 + 0.53)[:, 0]
    raw_d = db2 + 5.2 * nf
    m3 = raw_d > 0.0
    if not m3.any():
        return out.reshape(n, n, 4)
    idx3 = idx2[m3]
    p3, r3, q03, shape3, raw3 = p2[m3], r2[m3], q02[m3], nc2[m3] + nf[m3] - 0.5, raw_d[m3]
    star = np.array(NEBULA_STAR, np.float32)
    hollow = smoothstep(0.07, 0.40, np.linalg.norm((p3 - star) * np.array((1.0, 0.8, 1.0), np.float32), axis=1) + 0.25 * shape3)
    m4 = hollow > 0.0
    if not m4.any():
        return out.reshape(n, n, 4)
    idx4 = idx3[m4]
    p4, r4, q04, raw4, hol4 = p3[m4], r3[m4], q03[m4], raw3[m4], hollow[m4]
    clump = smoothstep(0.52, 0.66, sample3(volume, q04 * 0.33 + 0.71)[:, 2])
    gas = np.minimum(raw4, 1.5) * (1.0 + 2.6 * clump) * hol4 * (1.0 - smoothstep(0.95, 1.05, r4))
    m5 = gas > 0.001
    if not m5.any():
        return out.reshape(n, n, 4)
    idx5 = idx4[m5]
    p5, gas5 = p4[m5], gas[m5]
    to_star = star - p5
    range2 = np.sum(to_star * to_star, axis=1)
    col = sum(nebula_density(volume, p5 + to_star * ((j + 0.5) / 5.0)) for j in range(5)) * np.sqrt(range2) / 5.0
    uv = NEBULA_POWER / (range2 + 0.02) * np.exp(-7.0 * col)
    ionised = smoothstep(0.12, 0.9, uv)
    hard = smoothstep(1.6, 7.0, uv)
    sq = np.minimum(gas5 * gas5, 2.5)
    h_col, o_col, f_col = (np.array(c, np.float32) for c in NEBULA_PALETTE)
    shine = np.array(NEBULA_SHINE, np.float32)
    glow = (sq * ionised)[:, None] * h_col + (sq * hard * 0.9)[:, None] * o_col + (sq * 9.6 * ionised * (1.0 - ionised))[:, None] * f_col
    vis = NEBULA_POWER / (range2 + 0.05) * np.exp(-3.0 * col)
    glow += (0.05 * gas5 * vis)[:, None] * shine
    ext = gas5 * (1.0 - 0.8 * ionised)
    out[idx5, :3] = glow
    out[idx5, 3] = ext
    return out.reshape(n, n, 4)


def nebula_bricks(volume):
    """Bake sparse 256^3 emission+extinction brick atlas (9^3-padded RGBA8) and 32^3 EDT indirection map."""
    nv = BRICK_GRID * BRICK_SIZE + 1
    span = np.linspace(-NEBULA_HALF, NEBULA_HALF, nv, dtype=np.float32)
    ax_n, ay_n, az_n = NEBULA_SLOTS
    atlas = np.zeros((az_n * BRICK_PAD, ay_n * BRICK_PAD, ax_n * BRICK_PAD, 4), np.uint8)
    ind = np.zeros((BRICK_GRID, BRICK_GRID, BRICK_GRID, 4), np.uint8)
    occ = np.zeros((BRICK_GRID, BRICK_GRID, BRICK_GRID), dtype=bool)
    slab = np.zeros((BRICK_PAD, nv, nv, 4), np.float32)
    slab[0] = _nebula_slice(volume, span, span[0])
    count, peak_glow, peak_ext = 0, 0.0, 0.0
    for bz in range(BRICK_GRID):
        for k in range(1, BRICK_PAD):
            slab[k] = _nebula_slice(volume, span, span[bz * BRICK_SIZE + k])
        for by in range(BRICK_GRID):
            y0 = by * BRICK_SIZE
            for bx in range(BRICK_GRID):
                x0 = bx * BRICK_SIZE
                blk = slab[:, y0:y0 + BRICK_PAD, x0:x0 + BRICK_PAD, :]
                gmax = float(blk[..., :3].max())
                emax = float(blk[..., 3].max())
                if gmax <= 0.0 and emax <= 0.0:
                    continue
                if gmax > peak_glow:
                    peak_glow = gmax
                if emax > peak_ext:
                    peak_ext = emax
                code = int(np.clip(math.ceil(math.log2(gmax) * NEBULA_SCALE_STEP + NEBULA_SCALE_BIAS), 1, 255)) if gmax > 0.0 else 1
                scale = 2.0 ** ((code - NEBULA_SCALE_BIAS) / NEBULA_SCALE_STEP)
                q_rgb = np.clip(np.round(blk[..., :3] / scale * 255.0), 0, 255).astype(np.uint8)
                q_a = np.clip(np.round(blk[..., 3] / NEBULA_EXT_MAX * 255.0), 0, 255).astype(np.uint8)
                if q_rgb.max() == 0 and q_a.max() == 0:
                    continue
                assert count < ax_n * ay_n * az_n, f"nebula brick overflow: {count} >= {ax_n * ay_n * az_n}"
                az, rem = divmod(count, ax_n * ay_n)
                ay, ax = divmod(rem, ax_n)
                atlas[az * BRICK_PAD:(az + 1) * BRICK_PAD, ay * BRICK_PAD:(ay + 1) * BRICK_PAD, ax * BRICK_PAD:(ax + 1) * BRICK_PAD, :3] = q_rgb
                atlas[az * BRICK_PAD:(az + 1) * BRICK_PAD, ay * BRICK_PAD:(ay + 1) * BRICK_PAD, ax * BRICK_PAD:(ax + 1) * BRICK_PAD, 3] = q_a
                ind[bz, by, bx] = (ax, ay, az, code)
                occ[bz, by, bx] = True
                count += 1
        slab[0] = slab[BRICK_PAD - 1]
    edt = _brick_edt(occ)
    ind[~occ, 0] = edt[~occ]
    print(f"nebula bricks: {count}/{ax_n * ay_n * az_n} occupied ({count / 32768 * 100:.1f}%), peak_glow={peak_glow:.3f}, peak_ext={peak_ext:.3f}")
    return ind, atlas


def _cluster_slice(volume, span, along, z_val):
    """Evaluate exact cluster dust density on one 257x257 Z slice."""
    n = len(span)
    y, x = np.meshgrid(span, span, indexing="ij")
    p = np.stack([x.ravel(), y.ravel(), np.full(x.size, z_val, np.float32)], -1)
    r = np.linalg.norm(p, axis=1)
    out = np.zeros(p.shape[0], np.uint8)
    m0 = r < 1.0
    if not m0.any():
        return out.reshape(n, n)
    idx0 = np.nonzero(m0)[0]
    p0, r0 = p[idx0], r[idx0]
    q = p0 + CLUSTER_SEED
    q = q + 0.5 * (sample3(volume, q * 0.23) - 0.5)
    squeezed = q - along[None, :] * ((q @ along)[:, None] * CLUSTER_FIBRES)
    sheets = sample3(volume, squeezed * 0.9)[:, 0]
    c_base = (sheets - 0.51) * 5.0 - 2.4 * smoothstep(0.45, 1.0, r0)
    m1 = c_base > -0.88
    if not m1.any():
        return out.reshape(n, n)
    idx1 = idx0[m1]
    sq1, cb1 = squeezed[m1], c_base[m1]
    fibres = 1.0 - np.abs(2.0 * sample3(volume, sq1 * 3.1 + 0.31)[:, 1] - 1.0)
    d1 = cb1 + (fibres - 0.70) * 1.9
    m2 = d1 > -0.299
    if not m2.any():
        return out.reshape(n, n)
    idx2 = idx1[m2]
    sq2, d12 = sq1[m2], d1[m2]
    fine = sample3(volume, sq2 * 9.7 + 0.7)[:, 2]
    gas = np.clip(d12 + (fine - 0.5) * 0.6, 0.0, 1.0)
    gas = np.where(gas > 0.001, gas, 0.0)
    out[idx2] = np.clip(np.round(gas * 255.0), 0, 255).astype(np.uint8)
    return out.reshape(n, n)


def cluster_bricks(volume):
    """Bake sparse 256^3 cluster dust density brick atlas (9^3-padded R8) and 32^3 EDT indirection map."""
    nv = BRICK_GRID * BRICK_SIZE + 1
    span = np.linspace(-CLUSTER_HALF, CLUSTER_HALF, nv, dtype=np.float32)
    along = np.array((0.8, 0.5, 0.33), np.float32)
    along /= np.linalg.norm(along)
    ax_n, ay_n, az_n = CLUSTER_SLOTS
    atlas = np.zeros((az_n * BRICK_PAD, ay_n * BRICK_PAD, ax_n * BRICK_PAD), np.uint8)
    ind = np.zeros((BRICK_GRID, BRICK_GRID, BRICK_GRID, 4), np.uint8)
    occ = np.zeros((BRICK_GRID, BRICK_GRID, BRICK_GRID), dtype=bool)
    slab = np.zeros((BRICK_PAD, nv, nv), np.uint8)
    slab[0] = _cluster_slice(volume, span, along, span[0])
    count = 0
    for bz in range(BRICK_GRID):
        for k in range(1, BRICK_PAD):
            slab[k] = _cluster_slice(volume, span, along, span[bz * BRICK_SIZE + k])
        for by in range(BRICK_GRID):
            y0 = by * BRICK_SIZE
            for bx in range(BRICK_GRID):
                x0 = bx * BRICK_SIZE
                blk = slab[:, y0:y0 + BRICK_PAD, x0:x0 + BRICK_PAD]
                if blk.max() == 0:
                    continue
                assert count < ax_n * ay_n * az_n, f"cluster brick overflow: {count} >= {ax_n * ay_n * az_n}"
                az, rem = divmod(count, ax_n * ay_n)
                ay, ax = divmod(rem, ax_n)
                atlas[az * BRICK_PAD:(az + 1) * BRICK_PAD, ay * BRICK_PAD:(ay + 1) * BRICK_PAD, ax * BRICK_PAD:(ax + 1) * BRICK_PAD] = blk
                ind[bz, by, bx] = (ax, ay, az, 255)
                occ[bz, by, bx] = True
                count += 1
        slab[0] = slab[BRICK_PAD - 1]
    edt = _brick_edt(occ)
    ind[~occ, 0] = edt[~occ]
    print(f"cluster bricks: {count}/{ax_n * ay_n * az_n} occupied ({count / 32768 * 100:.1f}%)")
    return ind, atlas


# ------------------------------------------------------------------ clock glyphs

def glyphs():
    """Manrope 2-channel RG8 atlas at twice 1080p size: R = crisp glyph coverage, G = soft text shadow."""
    path = str(ROOT / "tools/fonts/manrope.woff2")
    sets = (("clock", 104, 200, "0123456789:"), ("date", 22, 400, "".join(sorted(set("".join(MONTHS)))) + "0123456789"))
    pad, scale = 44, 2
    atlas_w, atlas_h = 2048, 1280
    cells, x, y, line = [], 0, 0, 0
    crisp = Image.new("L", (atlas_w, atlas_h), 0)
    shadow = Image.new("L", (atlas_w, atlas_h), 0)
    for index, (_, size, weight, characters) in enumerate(sets):
        face = ImageFont.truetype(path, size * scale)
        face.set_variation_by_axes([weight])
        ascent, descent = face.getmetrics()
        height = ascent + descent + 2 * pad
        spread, blur = (11, 5) if index == 0 else (23, 12)
        for character in characters:
            advance = face.getlength(character)
            width = math.ceil(advance) + 2 * pad
            if x + width > atlas_w:
                x, y, line = 0, y + line, 0
            cell = Image.new("L", (width, height), 0)
            ImageDraw.Draw(cell).text((pad, pad), character, font=face, fill=255)
            crisp.paste(cell, (x, y))
            mask = cell.filter(ImageFilter.MaxFilter(spread)).filter(ImageFilter.GaussianBlur(blur))
            shadow.paste(mask, (x, y))
            cells.append((character, index, x, y, width, height, advance / scale))
            x, line = x + width, max(line, height)
        x, y, line = 0, y + line, 0
    assert y + line <= atlas_h
    rg = np.stack([np.asarray(crisp, np.uint8), np.asarray(shadow, np.uint8)], axis=-1)
    return rg, cells, pad / scale, scale


def header(catalogue, members, centre, giant, buckets, cells, pad, glyph_scale, rings, sites):
    star_count = len(catalogue)
    member_rows = ",\n".join("  {" + ", ".join(f"{v!r}f" for v in row.tolist()) + "}" for row in catalogue[:CLUSTER_BRIGHT])
    centre_text = ", ".join(f"{float(np.float32(v))!r}f" for v in centre)
    giant_place = ", ".join(f"{v!r}f" for v in catalogue[giant, :3].tolist())
    bucket_rows = ",\n".join(
        f"  {{{s}, {c}, {q}, {cx:.4f}f, {cy:.4f}f, {cz:.4f}f, {r:.4f}f}}"
        for s, c, q, cx, cy, cz, r in buckets
    )
    rows = ",\n".join(f"  {{'{c}', {s}, {x}, {y}, {w}, {h}, {a:.4f}f}}" for c, s, x, y, w, h, a in cells)
    # Mean optical depth of the rings in RING_DEPTH steps from RING_IN to RING_OUT.
    depth = (rings[:, 3] * 4).reshape(RING_DEPTH, -1).mean(axis=1)
    depth_rows = ",\n".join("  " + ", ".join(f"{v:.4f}f" for v in depth[n:n + 16]) for n in range(0, RING_DEPTH, 16))
    dense_rows, arm_rows = (",\n".join("  " + ", ".join(f"{{{px:.2f}f, {py:.2f}f}}" for px, py in places[n:n + 8])
                                       for n in range(0, len(places), 8)) for places in sites)
    return f"""// Generated by tools/bake.py. Do not edit.
#pragma once
namespace starlight::baked
{{
inline constexpr unsigned Magic = 0x{MAGIC:08X};
inline constexpr float Focal = {FOCAL:.6f}f;          // pixels per radian at 1920 x 1080
inline constexpr float DiskInner = {R_IN:.1f}f, DiskOuter = {R_OUT:.1f}f;
inline constexpr int GeoWidth = {GEO_WIDTH}, GeoHeight = {GEO_HEIGHT};
inline constexpr float GeoMaxB = {GEO_MAX_B:.1f}f, GeoBScale = {GEO_B_SCALE:.1f}f;
inline constexpr float GeoPhiAmp = {GEO_PHI_AMP:.2f}f, GeoPhiSoft = {GEO_PHI_SOFT:.1f}f;
inline constexpr int NoiseWidth = {NOISE[0]}, NoiseHeight = {NOISE[1]};
inline constexpr float NoiseGain = {NOISE_GAIN:.1f}f, SkyMax = {SKY_MAX:.2f}f;
inline constexpr int CoreFace = {CORE_FACE}, CoreStars = {CORE_STARS};
inline constexpr int Face = {FACE}, Stars = {star_count}, StarStride = 24;
// The red supergiant that the flight visits: row in the star file, and the place of that row in parsecs.
inline constexpr int Supergiant = {giant};
inline constexpr float SupergiantPlace[3] = {{{giant_place}}};
// The star cluster that the flight visits: the centre in parsecs, the count of members (bucket 0 of the star
// file), and a copy of the brightest rows (place in parsecs, light at 10 parsecs, colour). These members light the
// dust of the cluster.
inline constexpr float ClusterCentre[3] = {{{centre_text}}};
inline constexpr int ClusterMembers = {members}, ClusterBright = {CLUSTER_BRIGHT};
inline constexpr float ClusterStars[{CLUSTER_BRIGHT}][7] = {{
{member_rows}
}};
// Conservative world-space spatial buckets for CPU frustum culling on unlensed passes. Bucket 0 holds the cluster.
struct StarBucket {{ int start, count, quietCount; float cx, cy, cz, radius; }};
inline constexpr int BucketCount = {len(buckets)};
inline constexpr StarBucket StarBuckets[{len(buckets)}] = {{
{bucket_rows}
}};
inline constexpr int PlanetWidth = {PLANET[0]}, PlanetHeight = {PLANET[1]}, RingCount = {RINGS}, MoonWidth = {MOON[0]}, MoonHeight = {MOON[1]};
inline constexpr float PlanetPolar = {PLANET_POLAR:.3f}f, RingInner = {RING_IN:.2f}f, RingOuter = {RING_OUT:.2f}f;   // planet radii
// The top view of the galaxy: samples per edge, the place of the Sun in the picture (from the left, from the top;
// the centre of the galaxy lies above the Sun), the width of the picture in kiloparsecs. The count of far galaxies.
inline constexpr int GalaxyMap = {GALAXY_MAP}, FarGalaxies = {FAR_GALAXIES};
inline constexpr float GalaxySun[2] = {{{GALAXY_SUN[0]}f, {GALAXY_SUN[1]}f}}, GalaxyWidth = {GALAXY_WIDTH}f;
// Places for the music lights, from the light of the top view: kiloparsecs in galactic axes, the Sun at the origin.
// Dense places follow the bar and the inner arms. Arm places follow the ridges of the arms. Both run from the centre outward.
inline constexpr int GalaxyDense = {GALAXY_DENSE}, GalaxyArms = {GALAXY_ARMS};
inline constexpr float GalaxyDensePlaces[{GALAXY_DENSE}][2] = {{
{dense_rows}
}};
inline constexpr float GalaxyArmPlaces[{GALAXY_ARMS}][2] = {{
{arm_rows}
}};
inline constexpr int CloudSize = {CLOUDS}, BrickGrid = {BRICK_GRID}, BrickSize = {BRICK_SIZE}, BrickPad = {BRICK_PAD};
// Sparse 256^3 brick atlases for nebula (RGBA8) and cluster dust (R8), with 32^3 EDT indirection maps.
inline constexpr int NebulaAtlas[3] = {{{NEBULA_SLOTS[0] * BRICK_PAD}, {NEBULA_SLOTS[1] * BRICK_PAD}, {NEBULA_SLOTS[2] * BRICK_PAD}}};
inline constexpr int ClusterAtlas[3] = {{{CLUSTER_SLOTS[0] * BRICK_PAD}, {CLUSTER_SLOTS[1] * BRICK_PAD}, {CLUSTER_SLOTS[2] * BRICK_PAD}}};
inline constexpr float NebulaHalf = {NEBULA_HALF:.2f}f, NebulaStar[3] = {{{NEBULA_STAR[0]:.2f}f, {NEBULA_STAR[1]:.2f}f, {NEBULA_STAR[2]:.2f}f}};
inline constexpr float NebulaExtMax = {NEBULA_EXT_MAX:.2f}f, NebulaScaleBias = {NEBULA_SCALE_BIAS:.1f}f, NebulaScaleStep = {NEBULA_SCALE_STEP:.1f}f;
inline constexpr float ClusterHalf = {CLUSTER_HALF:.1f}f;
// Optical depth of the rings in even steps from RingInner to RingOuter.
inline constexpr float RingDepth[{RING_DEPTH}] = {{
{depth_rows}
}};
inline constexpr int AtlasWidth = 2048, AtlasHeight = 1280, AtlasChannels = 2;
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
    parser.add_argument("--only", nargs="*", default=[], help="stars, sky, core, gas, geo, planet, worlds, nebula, galaxy, glyphs")
    args = parser.parse_args()
    sys.path.insert(0, str(args.cosmos))
    import render_cosmos as rc
    wanted = lambda name: not args.only or name in args.only
    OUT.mkdir(parents=True, exist_ok=True)
    catalogue, packed_stars, members, centre, giant, buckets = stars(args.data / "hipparcos.tsv")
    atlas, cells, pad, glyph_scale = glyphs()
    if wanted("stars"):
        write("stars.bin", (len(catalogue), 24, 0), packed_stars)
    if wanted("core"):
        write("nucleus.bin", (CORE_STARS, 24, 0), central_stars())
        write("bulge.bin", (CORE_FACE, CORE_FACE, 3), np.stack(list(central_sky())), paeth_shape=(6*CORE_FACE, CORE_FACE, 3))
    if wanted("worlds"):
        # Plain zlib: the maps load in flight, at the stop change, where a Paeth decode pass would add to the hitch.
        write("jupiter.bin", (*PLANET, 3), coded(jupiter_surface(args.data / "jupiter_cassini.tif")))
        write("proxima.bin", (*PLANET, 3), coded(rocky_surface(rc)))
    if wanted("glyphs"):
        # Plain zlib avoids a full 5 MiB Paeth reconstruction at every screensaver start.
        write("glyphs.bin", (atlas.shape[1], atlas.shape[0], 2), atlas)
    if wanted("sky"):
        write("sky.bin", (FACE, FACE, 3), sky_cube(rc, args.data / "milkyway_2020_4k.exr"), paeth_shape=(6 * FACE, FACE, 3))
    if wanted("gas"):
        write("noise.bin", (NOISE[0], NOISE[1], 1), gas_texture(rc), paeth_shape=(NOISE[1], NOISE[0], 1))
    if wanted("geo"):
        write("geodesic.bin", (GEO_WIDTH, GEO_HEIGHT, 2), geodesic_table())
    rings = ring_profile()
    if wanted("planet"):
        write("planet.bin", (PLANET[0], PLANET[1], 3), coded(giant_surface(rc)), paeth_shape=(PLANET[1], PLANET[0], 3))
        write("rings.bin", (RINGS, 1, 4), coded(rings))
        write("moon.bin", (MOON[0], MOON[1], 3), coded(moon_surface(rc)), paeth_shape=(MOON[1], MOON[0], 3))
    if wanted("nebula"):
        volume = cloud_volume()
        vol_u8 = np.clip(np.round(volume * 255), 0, 255).astype(np.uint8)
        vol_f = vol_u8.astype(np.float32) / 255.0
        write("clouds.bin", (CLOUDS, CLOUDS, 3), vol_u8, paeth_shape=(CLOUDS * CLOUDS, CLOUDS, 3))
        # Bake sparse 256^3 brick atlases (9^3-padded seamless trilinear bricks) + 32^3 box-to-box EDT indirection maps.
        neb_ind, neb_atlas = nebula_bricks(vol_f)
        nw, nh, nd = NEBULA_SLOTS[0] * BRICK_PAD, NEBULA_SLOTS[1] * BRICK_PAD, NEBULA_SLOTS[2] * BRICK_PAD
        write("nebula_ind.bin", (BRICK_GRID, BRICK_GRID, 4), neb_ind)
        write("nebula_bricks.bin", (nw, nh * nd, 4), neb_atlas, paeth_shape=(nd * nh, nw, 4))
        clu_ind, clu_atlas = cluster_bricks(vol_f)
        cw, ch, cd = CLUSTER_SLOTS[0] * BRICK_PAD, CLUSTER_SLOTS[1] * BRICK_PAD, CLUSTER_SLOTS[2] * BRICK_PAD
        write("cluster_ind.bin", (BRICK_GRID, BRICK_GRID, 4), clu_ind)
        write("cluster_bricks.bin", (cw, ch * cd, 1), clu_atlas, paeth_shape=(cd * ch, cw, 1))
    top = Image.open(args.data / "milkyway_top.jpg").convert("RGB").resize((GALAXY_MAP, GALAXY_MAP), Image.LANCZOS)
    if wanted("galaxy"):
        write("galaxy.bin", (GALAXY_MAP, GALAXY_MAP, 3), np.asarray(top), paeth_shape=(GALAXY_MAP, GALAXY_MAP, 3))
        write("galaxies.bin", (FAR_GALAXIES, 8, 0), far_galaxies())
    (ROOT / "src").mkdir(exist_ok=True)
    (ROOT / "src/Baked.h").write_text(header(catalogue, members, centre, giant, buckets, cells, pad, glyph_scale, rings, galaxy_sites(top)))
    print("stars", len(catalogue), "glyphs", len(cells))


if __name__ == "__main__":
    main()
