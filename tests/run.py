"""Check the manifest and the baked data, then build and run the host scene checks outside the source tree."""
import pathlib
import re
import struct
import subprocess
import tempfile
import xml.etree.ElementTree as ET

root = pathlib.Path(__file__).resolve().parents[1]
manifest = ET.parse(root / "addon.xml").getroot()
assert manifest.find("extension[@point='xbmc.ui.screensaver']").get("library_linux") == "screensaver.starlight.so"
# Every data file must carry the size that the generated header promises to the renderer.
baked = (root / "src/Baked.h").read_text()
value = lambda name: int(re.search(r"\b%s = (\d+)" % name, baked)[1])
expected = {
    "stars.bin": ((value("Stars"), 7, 0), value("Stars") * 28),
    "sky.bin": ((value("Face"), value("Face"), 3), 6 * value("Face") ** 2 * 3),
    "noise.bin": ((value("NoiseWidth"), value("NoiseHeight"), 1), value("NoiseWidth") * value("NoiseHeight")),
    "planet.bin": ((value("PlanetWidth"), value("PlanetHeight"), 3), value("PlanetWidth") * value("PlanetHeight") * 3),
    "rings.bin": ((value("RingCount"), 1, 4), value("RingCount") * 4),
    "moon.bin": ((value("MoonWidth"), value("MoonHeight"), 3), value("MoonWidth") * value("MoonHeight") * 3),
    "clouds.bin": ((value("CloudSize"), value("CloudSize"), 3), value("CloudSize") ** 3 * 3),
    "nebula.bin": ((value("NebulaSize"), value("NebulaSize"), 1), value("NebulaSize") ** 3),
    "galaxy.bin": ((value("GalaxyMap"), value("GalaxyMap"), 3), value("GalaxyMap") ** 2 * 3),
    "galaxies.bin": ((value("FarGalaxies"), 8, 0), value("FarGalaxies") * 32),
    "glyphs.bin": ((value("AtlasWidth"), value("AtlasHeight"), 1), value("AtlasWidth") * value("AtlasHeight")),
}
for name, (header, size) in expected.items():
    data = (root / "resources/data" / name).read_bytes()
    assert struct.unpack_from("<4I", data) == (0x31444C53,) + header, name
    assert len(data) == 16 + size, name
# The star shader and the scene trust the order of the star file. The members of the star cluster come first, the
# brightest member first: the shader gives these rows the light cap of the cluster, and the header holds a copy of
# the brightest rows for the scene. The other stars follow in the order of their light as seen from the Sun: the
# Quiet sky style draws the first quarter of the file. The header names the row of the red supergiant.
stars = list(struct.iter_unpack("<7f", (root / "resources/data/stars.bin").read_bytes()[16:]))
numbers = lambda name: [float(v) for v in re.findall(r"(-?\d[\d.e+-]*)f\b", re.search(r"\b%s(?:\[\d+\])* = \{(.*?)\};" % name, baked, re.S)[1])]
centre, members = numbers("ClusterCentre"), value("ClusterMembers")
# The bake keeps every member within 9 parsecs of the centre on each axis.
assert all(abs(star[axis] - centre[axis]) <= 9 for star in stars[:members] for axis in range(3)), "a row before ClusterMembers is not a member"
assert all(stars[n][3] >= stars[n + 1][3] for n in range(members - 1)), "the members are not in the order of their light"
assert numbers("ClusterStars") == [v for star in stars[:value("ClusterBright")] for v in star], "ClusterStars is not the start of the star file"
seen = [star[3] / sum(v * v for v in star[:3]) for star in stars[members:]]
assert all(seen[n] >= seen[n + 1] * (1 - 1e-4) for n in range(len(seen) - 1)), "the stars after the members are not in the order of their light"
assert list(stars[value("Supergiant")][:3]) == numbers("SupergiantPlace"), "the row Supergiant is not at SupergiantPlace"
with tempfile.TemporaryDirectory(prefix="starlight-host-") as build:
    subprocess.run(["cmake", "-S", str(root), "-B", build,
                    "-DSTARLIGHT_BUILD_ADDON=OFF", "-DCMAKE_BUILD_TYPE=Release"], check=True)
    subprocess.run(["cmake", "--build", build, "-j2"], check=True)
    subprocess.run(["ctest", "--test-dir", build, "--output-on-failure"], check=True)
