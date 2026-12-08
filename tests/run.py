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
    "lens.bin": ((value("Rings"), value("Lut"), 0), (value("Rings") * 2 + value("Lut") * 4) * 4),
    "stars.bin": ((value("Stars"), 6, 0), value("Stars") * 24),
    "sky.bin": ((value("Face"), value("Face"), 3), 6 * value("Face") ** 2 * 3),
    "disk0.bin": ((value("MapWidth"), value("MapHeight"), 4), value("MapWidth") * value("MapHeight") * 8),
    "disk1.bin": ((value("MapWidth"), value("MapHeight"), 4), value("MapWidth") * value("MapHeight") * 8),
    "disk2.bin": ((value("MapWidth"), value("MapHeight"), 4), value("MapWidth") * value("MapHeight") * 4),
    "noise.bin": ((value("NoiseWidth"), value("NoiseHeight"), 1), value("NoiseWidth") * value("NoiseHeight")),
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
