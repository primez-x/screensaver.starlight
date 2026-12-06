"""Check the package, source assets, and independent window contract."""

import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
SKIN = ROOT / "resources/skins/Default"
WINDOW = SKIN / "1080i/screensaver-starlight.xml"


class PackageTests(unittest.TestCase):
    def test_xml_and_metadata(self):
        for path in ROOT.rglob("*.xml"):
            with self.subTest(path=path.relative_to(ROOT)):
                ET.parse(path)
        addon = ET.parse(ROOT / "addon.xml").getroot()
        self.assertEqual(addon.get("id"), "screensaver.starlight")
        self.assertRegex(addon.get("version") or "", r"^\d+\.\d+\.\d+$")
        self.assertEqual(addon.get("provider-name"), "primez-x")
        self.assertEqual(addon.find("requires/import").attrib,
                         {"addon": "xbmc.python", "version": "3.0.0"})
        extension = addon.find("extension[@point='xbmc.ui.screensaver']")
        self.assertEqual(extension.get("library"), "default.py")
        metadata = addon.find("extension[@point='xbmc.addon.metadata']")
        self.assertEqual(metadata.findtext("license"), "GPL-2.0-or-later")
        self.assertTrue((metadata.findtext("news") or "").startswith("v" + addon.get("version")))
        for asset in metadata.findall("assets/*"):
            self.assertTrue((ROOT / asset.text).is_file())

    def test_settings_and_translations(self):
        settings = ET.parse(ROOT / "resources/settings.xml").getroot()
        self.assertEqual(settings.get("version"), "1")
        self.assertEqual(settings.find("section").get("id"), "screensaver.starlight")
        by_id = {node.get("id"): node for node in settings.iter("setting")}
        self.assertEqual(by_id["style"].findtext("default"), "0")
        self.assertEqual(by_id["show_clock"].findtext("default"), "true")
        self.assertEqual(by_id["ambient_effects"].findtext("default"), "true")
        options = by_id["style"].findall("constraints/options/option")
        self.assertEqual([option.text for option in options], ["0", "1"])
        po = (ROOT / "resources/language/resource.language.en_gb/strings.po").read_text()
        labels = set(re.findall(r'msgctxt "#(\d+)"', po))
        for node in settings.iter():
            for key in ("label", "help"):
                if node.get(key, "").isdigit():
                    self.assertIn(node.get(key), labels)

    def test_textures_and_memory(self):
        """Every texture resolves, and one frame's textures fit the GPU budget.

        Failure cases: a clock or date label selects a missing glyph; a master
        exceeds the GLES texture size; the scene loads more than 32 MB of texels.
        """
        window = ET.parse(WINDOW).getroot()
        textures = list(window.iter("texture"))
        self.assertGreater(len(textures), 10)
        labels = {"$INFO[System.Time(hh)]": [f"{n:02}" for n in range(24)] + [str(n) for n in range(1, 10)],
                  "$INFO[System.Time(mm)]": [f"{n:02}" for n in range(60)],
                  "$INFO[System.Date(mm)]": [f"{n:02}" for n in range(1, 13)],
                  "$INFO[System.Date(d)]": [str(n) for n in range(1, 32)]}
        frame = set()
        for node in textures:
            names = [node.text]
            for label, values in labels.items():
                if label in node.text:
                    names = [node.text.replace(label, value) for value in values]
            frame.add(names[0])
            for name in names:
                with self.subTest(texture=name):
                    self.assertTrue((SKIN / "media" / name).is_file())
        for path in (SKIN / "media").rglob("*.png"):
            with Image.open(path) as image:
                self.assertLessEqual(max(image.size), 2048)
        memory = 0
        for name in frame - {"sky-quiet.png"}:
            with Image.open(SKIN / "media" / name) as image:
                memory += image.width * image.height * 4
        self.assertLess(memory, 32 * 1024 * 1024)

    def test_starfield_backgrounds_are_precomposed_and_opaque(self):
        window = ET.parse(WINDOW).getroot()
        for style in ('deep', 'quiet'):
            path = SKIN / 'media' / ('sky-' + style + '.png')
            self.assertTrue(path.is_file())
            with Image.open(path) as image:
                self.assertEqual(image.mode, 'RGB')
        # Blended stars are tight sprites, never another full-screen layer.
        star_area = sum(int(control.findtext('width')) * int(control.findtext('height'))
                        for control in window.iter('control')
                        if control.findtext('texture', '').startswith('stars-'))
        self.assertLess(star_area, 1920 * 1080 // 4)

    def test_horizon_base_keeps_the_shadow_opaque(self):
        """Only overlays fade; the base layer's shadow must hide the stars behind the hole."""
        window = ET.parse(WINDOW).getroot()
        base = next(c for c in window.iter('control') if c.findtext('texture') == 'horizon-base.png')
        self.assertFalse(base.findall('animation'))
        self.assertIsNone(base.find('visible'))
        with Image.open(SKIN / 'media/horizon-base.png') as image:
            width, height = image.size
            self.assertEqual(image.getpixel((width // 2, height // 2))[3], 255)
            self.assertEqual(image.getpixel((width // 2, height // 2))[:3], (0, 0, 0))

    def test_scene_contract(self):
        window = ET.parse(WINDOW).getroot()
        self.assertIsNone(window.get("modality"))
        whole_scene = window.find("controls/control[@id='100']")
        self.assertIsNotNone(whole_scene)
        drift = whole_scene.findall("animation[@effect='slide']")
        self.assertTrue(any(node.get("pulse") == "true" for node in drift))
        self.assertTrue(all(node.get("condition") == "true" for node in drift))
        self.assertIsNotNone(whole_scene.find(".//control[@id='500']"))
        self.assertIsNotNone(whole_scene.find(".//control[@id='600']"))
        self.assertEqual(len(whole_scene.findall(".//control[@id='400']/control")), 4)
        self.assertLessEqual(len(list(window.iter("control"))), 40)
        self.assertFalse(list(window.iter("include")))

    def test_event_animation_contract(self):
        window = ET.parse(WINDOW).getroot()
        for effect in list(window.iter("animation")) + list(window.iter("effect")):
            if effect.get("time") is not None:
                self.assertGreater(int(effect.get("time")), 0)
        for control in window.iter("control"):
            animations = control.findall("animation")
            if any(node.get("type") == "Visible" or node.text == "Visible" for node in animations):
                self.assertIsNotNone(control.find("visible"), control.get("id"))
                self.assertEqual(animations[-1].get("effect"), "rotate", control.get("id"))

    def test_source_names(self):
        forbidden = ["arctic" + ".fuse", "jurial" + "munkey",
                     "starlight" + "-af3", "est" + "uary"]
        for path in ROOT.rglob("*"):
            if not path.is_file() or ".git" in path.parts or path.suffix not in {
                    ".py", ".xml", ".po", ".json", ".md", ".yml"}:
                continue
            source = path.read_text().lower()
            for term in forbidden:
                with self.subTest(path=path.relative_to(ROOT), term=term):
                    self.assertNotIn(term, source)

    def test_publish_command(self):
        config = json.loads((ROOT / ".primez-publish.json").read_text())
        self.assertEqual(config["branch"], "main")
        self.assertIn(["python3", "-m", "unittest", "discover", "-s", "tests"], config["tests"])


class TextureBuildTests(unittest.TestCase):
    def test_two_builds_are_identical_and_cover_the_package(self):
        def hashes(directory):
            return {str(path.relative_to(directory)): hashlib.sha256(path.read_bytes()).hexdigest()
                    for path in directory.rglob("*") if path.is_file()}

        with tempfile.TemporaryDirectory(dir=ROOT / "tests") as temp:
            first, second = Path(temp) / "first", Path(temp) / "second"
            for output in (first, second):
                subprocess.run([sys.executable, str(ROOT / "tools/build_textures.py"),
                                "--output", str(output)], check=True, capture_output=True)
            self.assertEqual(hashes(first), hashes(second))
            for relative in hashes(first):
                self.assertTrue((ROOT / relative).is_file(), relative)
                with Image.open(first / relative) as generated, Image.open(ROOT / relative) as packaged:
                    self.assertEqual(generated.size, packaged.size, relative)


if __name__ == "__main__":
    unittest.main()
