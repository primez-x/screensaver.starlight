"""Check the manifest and the baked data, then build and run the host scene checks outside the source tree."""
import math
import pathlib
import re
import struct
import subprocess
import tempfile
import xml.etree.ElementTree as ET
import zlib

root = pathlib.Path(__file__).resolve().parents[1]
manifest = ET.parse(root / "addon.xml").getroot()
assert manifest.find("extension[@point='xbmc.ui.screensaver']").get("library_linux") == "screensaver.starlight.so"


def unpaeth(raw, width, bpp):
    stride = width * bpp
    assert len(raw) % stride == 0
    buf = bytearray(raw)
    rows = len(buf) // stride
    for row in range(rows):
        base = row * stride
        prev = base - stride
        for i in range(stride):
            left = buf[base + i - bpp] if i >= bpp else 0
            up = buf[prev + i] if row > 0 else 0
            ul = buf[prev + i - bpp] if (row > 0 and i >= bpp) else 0
            p = left + up - ul
            pa, pb, pc = abs(p - left), abs(p - up), abs(p - ul)
            pred = left if (pa <= pb and pa <= pc) else (up if pb <= pc else ul)
            buf[base + i] = (buf[base + i] + pred) & 0xFF
    return bytes(buf)


def load_sld2(path, expect_header, expect_bytes):
    raw = path.read_bytes()
    magic, d0, d1, d2, flags = struct.unpack_from("<5I", raw)
    assert (magic, d0, d1, d2) == (0x32444C53,) + expect_header, (path.name, (magic, d0, d1, d2), expect_header)
    body = raw[20:]
    if flags == 0:
        data = body
    elif flags == 1:
        data = zlib.decompress(body)
    elif flags == 3:
        data = unpaeth(zlib.decompress(body), d0, d2)
    else:
        raise AssertionError(f"unknown SLD2 flags {flags} in {path.name}")
    assert len(data) == expect_bytes, (path.name, len(data), expect_bytes)
    return data


# Every data file must carry the header and uncompressed size that Baked.h promises to the renderer.
baked = (root / "src/Baked.h").read_text()
value = lambda name: int(re.search(r"\b%s = (\d+)" % name, baked)[1])
ints = lambda name: [int(v) for v in re.findall(r"\d+", re.search(r"\b%s\[\d+\] = \{(.*?)\};" % name, baked, re.S)[1])]
neb_atlas, clu_atlas = ints("NebulaAtlas"), ints("ClusterAtlas")
expected = {
    "nucleus.bin": ((value("CoreStars"), value("StarStride"), 0), value("CoreStars") * value("StarStride")),
    "bulge.bin": ((value("CoreFace"), value("CoreFace"), 3), 6 * value("CoreFace") ** 2 * 3),
    "jupiter.bin": ((value("PlanetWidth"), value("PlanetHeight"), 3), value("PlanetWidth") * value("PlanetHeight") * 3),
    "proxima.bin": ((value("PlanetWidth"), value("PlanetHeight"), 3), value("PlanetWidth") * value("PlanetHeight") * 3),
    "stars.bin": ((value("Stars"), value("StarStride"), 0), value("Stars") * value("StarStride")),
    "sky.bin": ((value("Face"), value("Face"), 3), 6 * value("Face") ** 2 * 3),
    "noise.bin": ((value("NoiseWidth"), value("NoiseHeight"), 1), value("NoiseWidth") * value("NoiseHeight")),
    "geodesic.bin": ((value("GeoWidth"), value("GeoHeight"), 2), value("GeoWidth") * value("GeoHeight") * 2),
    "planet.bin": ((value("PlanetWidth"), value("PlanetHeight"), 3), value("PlanetWidth") * value("PlanetHeight") * 3),
    "rings.bin": ((value("RingCount"), 1, 4), value("RingCount") * 4),
    "moon.bin": ((value("MoonWidth"), value("MoonHeight"), 3), value("MoonWidth") * value("MoonHeight") * 3),
    "clouds.bin": ((value("CloudSize"), value("CloudSize"), 3), value("CloudSize") ** 3 * 3),
    "nebula_ind.bin": ((value("BrickGrid"), value("BrickGrid"), 4), value("BrickGrid") ** 3 * 4),
    "nebula_bricks.bin": ((neb_atlas[0], neb_atlas[1] * neb_atlas[2], 4), neb_atlas[0] * neb_atlas[1] * neb_atlas[2] * 4),
    "cluster_ind.bin": ((value("BrickGrid"), value("BrickGrid"), 4), value("BrickGrid") ** 3 * 4),
    "cluster_bricks.bin": ((clu_atlas[0], clu_atlas[1] * clu_atlas[2], 1), clu_atlas[0] * clu_atlas[1] * clu_atlas[2]),
    "galaxy.bin": ((value("GalaxyMap"), value("GalaxyMap"), 3), value("GalaxyMap") ** 2 * 3),
    "galaxies.bin": ((value("FarGalaxies"), 8, 0), value("FarGalaxies") * 32),
    "glyphs.bin": ((value("AtlasWidth"), value("AtlasHeight"), value("AtlasChannels")),
                   value("AtlasWidth") * value("AtlasHeight") * value("AtlasChannels")),
}
unpacked = {}
for name, (header, size) in expected.items():
    unpacked[name] = load_sld2(root / "resources/data" / name, header, size)

# Nuclear stars must surround the observer, including the bright quarter in Quiet sky.
core_stars = value("CoreStars")
octants = [0] * 8
bright_inner = [0] * 8
last = math.inf
for i, (x, y, z, light, *colour) in enumerate(struct.iter_unpack("<4f4H", unpacked["nucleus.bin"])):
    distance2 = x*x + y*y + z*z
    flux = light / distance2
    assert 0 < flux <= last * 1.00001, "central stars must be in apparent brightness order"
    last = flux
    if i < core_stars // 4:
        sector = (x > 0) + 2 * (y > 0) + 4 * (z > 0)
        octants[sector] += 1
        # Count resolved stars in the inner parsec with a peak of at least one unit of linear light.
        if distance2 <= 1 and flux * 100 >= 1:
            bright_inner[sector] += 1
assert min(octants) > core_stars // 100, "empty sector in the nuclear cluster"
assert min(bright_inner) >= 500, "bright stars do not surround the camera in the inner parsec"

# Check star buckets, cluster members, Quiet sky share, and Supergiant row.
stars = list(struct.iter_unpack("<4f4H", unpacked["stars.bin"]))
numbers = lambda name: [float(v) for v in re.findall(r"(-?\d[\d.e+-]*)f\b", re.search(r"\b%s(?:\[\d+\])* = \{(.*?)\};" % name, baked, re.S)[1])]
centre, members = numbers("ClusterCentre"), value("ClusterMembers")
# Bucket 0 holds every cluster member within 9 parsecs of ClusterCentre, brightest first.
assert all(abs(star[axis] - centre[axis]) <= 9 for star in stars[:members] for axis in range(3)), "a row before ClusterMembers is not a member"
assert all(stars[n][3] >= stars[n + 1][3] for n in range(members - 1)), "the members are not in the order of their light"
cluster_bright = numbers("ClusterStars")
for idx in range(value("ClusterBright")):
    row = stars[idx]
    want = cluster_bright[idx * 7 : (idx + 1) * 7]
    assert list(row[:4]) == want[:4], f"ClusterStars[{idx}] position/light mismatch"
    for ch in range(3):
        assert abs(row[4 + ch] / 65535.0 - want[4 + ch]) < 2e-5, f"ClusterStars[{idx}] colour mismatch"

bucket_block = re.search(r"\bStarBuckets\[\d+\] = \{(.*?)\};", baked, re.S)[1]
buckets = [
    (int(m[1]), int(m[2]), int(m[3]), float(m[4]), float(m[5]), float(m[6]), float(m[7]))
    for m in re.finditer(r"\{(\d+),\s*(\d+),\s*(\d+),\s*(-?[\d.e+-]+)f,\s*(-?[\d.e+-]+)f,\s*(-?[\d.e+-]+)f,\s*(-?[\d.e+-]+)f\}", bucket_block)
]
assert len(buckets) == value("BucketCount"), "bucket count mismatch"
assert buckets[0][:3] == (0, members, members), "bucket 0 must hold all cluster members"
cursor = 0
quiet_total = 0
for start, count, qcount, cx, cy, cz, radius in buckets:
    assert start == cursor and count > 0 and 0 <= qcount <= count, (start, cursor, count, qcount)
    for row in stars[start : start + count]:
        dist = math.sqrt((row[0] - cx) ** 2 + (row[1] - cy) ** 2 + (row[2] - cz) ** 2)
        assert dist <= radius + 1e-2, f"star outside bucket sphere: {dist} > {radius}"
    cursor += count
    quiet_total += qcount
assert cursor == len(stars), "buckets do not cover stars.bin"
assert abs((quiet_total - members) / (len(stars) - members) - 0.25) < 0.01, "quiet share drifted from 25%"
assert list(stars[value("Supergiant")][:3]) == numbers("SupergiantPlace"), "the row Supergiant is not at SupergiantPlace"

# Jupiter carries a real cloud map: rows from south to north, columns from longitude -180 toward the east.
jw, jh = value("PlanetWidth"), value("PlanetHeight")
jupiter = unpacked["jupiter.bin"]
row_at = lambda lat: min(jh - 1, int((lat + 90) / 180 * jh))
col_at = lambda lon: int((lon + 180) / 360 * jw) % jw
texel = lambda x, y: jupiter[3 * (y * jw + x % jw) : 3 * (y * jw + x % jw) + 3]
luma = lambda x, y: sum(texel(x, y)) / 3


def spread(lon0, lon1, lat0, lat1):
    values = [luma(x, y) for y in range(row_at(lat0), row_at(lat1)) for x in range(col_at(lon0), col_at(lon0) + int((lon1 - lon0) / 360 * jw))]
    mean = sum(values) / len(values)
    return math.sqrt(sum((v - mean) ** 2 for v in values) / len(values))


# The Great Red Spot is the reddest feature and sits near 22 degrees south (a map upside down puts the spot north).
redness = []
for y in range(row_at(-60), row_at(60) - 8, 8):
    for x in range(0, jw, 8):
        block = [texel(x + i, y + k) for k in range(8) for i in range(8)]
        redness.append((sum(p[0] - p[2] for p in block) / 64, x + 4, y + 4))
_, spot_x, spot_y = max(redness)
spot_lat, spot_lon = (spot_y + 0.5) / jh * 180 - 90, (spot_x + 0.5) / jw * 360 - 180
assert -27 < spot_lat < -17, f"the Great Red Spot is at latitude {spot_lat:.1f}, not near 22 S"
# The turbulent wake of the spot trails to the west, in the belt north of the spot (a mirrored map puts the wake east).
west, east = spread(spot_lon - 40, spot_lon - 12, spot_lat + 4, spot_lat + 10), spread(spot_lon + 12, spot_lon + 40, spot_lat + 4, spot_lat + 10)
assert west > 1.3 * east, f"the wake of the Great Red Spot is not west of the spot ({west:.1f} west, {east:.1f} east)"
# No seam where longitude wraps: the step from the last column to the first is like a step between neighbours.
step = lambda x: sum(abs(a - b) for y in range(jh) for a, b in zip(texel(x, y), texel(x + 1, y))) / (3 * jh)
assert step(jw - 1) <= 2 * sum(step(x) for x in range(0, jw - 1, 128)) / len(range(0, jw - 1, 128)), "seam where longitude wraps"
# No flat disc and no ring round the poles: rows near a pole keep cloud detail and change smoothly.
rows = [sum(luma(x, y) for x in range(0, jw, 4)) / (jw // 4) for y in range(jh)]
for y in list(range(3, row_at(-60))) + list(range(row_at(60), jh - 3)):
    assert max(luma(x, y) for x in range(0, jw, 4)) - min(luma(x, y) for x in range(0, jw, 4)) >= 2, f"row {y} near a pole is flat"
    assert abs(rows[y + 1] - rows[y]) <= 3, f"ring at row {y} near a pole"
# Reflectance stays near the geometric albedo of Jupiter (0.5): the exposure and the lights of the stop assume that.
albedo = sum((v / 255) ** 2 for v in jupiter) / len(jupiter)
assert 0.38 < albedo < 0.62, f"mean reflectance of Jupiter {albedo:.2f}"
# The brightest zones keep their cloud detail: almost no texel sits at full scale.
clipped = sum(1 for i in range(0, len(jupiter), 3) if 255 in jupiter[i : i + 3]) / (jw * jh)
assert clipped < 0.001, f"{clipped:.2%} of the Jupiter map is clipped to white"
# Maps that load in flight are plain zlib: a Paeth row filter adds a full decode pass at the stop change.
for name in ("jupiter.bin", "proxima.bin"):
    assert struct.unpack_from("<5I", (root / "resources/data" / name).read_bytes())[4] == 1, f"{name} must be plain zlib"

with tempfile.TemporaryDirectory(prefix="starlight-host-") as build:
    subprocess.run(["cmake", "-S", str(root), "-B", build,
                    "-DSTARLIGHT_BUILD_ADDON=OFF", "-DCMAKE_BUILD_TYPE=Release"], check=True)
    subprocess.run(["cmake", "--build", build, "-j2"], check=True)
    subprocess.run(["ctest", "--test-dir", build, "--output-on-failure"], check=True)
    geo_raw = pathlib.Path(build) / "geodesic.raw"
    geo_raw.write_bytes(unpacked["geodesic.bin"])
    subprocess.run([str(pathlib.Path(build) / "paths_test"), str(geo_raw)], check=True)
