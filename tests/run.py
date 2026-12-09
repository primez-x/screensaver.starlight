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
    "glyphs.bin": ((value("AtlasWidth"), value("AtlasHeight"), 1), value("AtlasWidth") * value("AtlasHeight")),
}
for name, (header, size) in expected.items():
    data = (root / "resources/data" / name).read_bytes()
    assert struct.unpack_from("<4I", data) == (0x31444C53,) + header, name
    assert len(data) == 16 + size, name
with tempfile.TemporaryDirectory(prefix="starlight-host-") as build:
    subprocess.run(["cmake", "-S", str(root), "-B", build,
                    "-DSTARLIGHT_BUILD_ADDON=OFF", "-DCMAKE_BUILD_TYPE=Release"], check=True)
    subprocess.run(["cmake", "--build", build, "-j2"], check=True)
    subprocess.run(["ctest", "--test-dir", build, "--output-on-failure"], check=True)
