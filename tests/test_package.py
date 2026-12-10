"""The staged package must load as a CoreELEC 32-bit hard-float Kodi screensaver."""
from pathlib import Path
import struct
import unittest
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]


class PackageTests(unittest.TestCase):
    def test_module_matches_manifest_and_target(self):
        addon = ET.parse(ROOT / 'addon.xml').getroot()
        self.assertEqual(addon.get('id'), 'screensaver.starlight')
        library = addon.find("extension[@point='xbmc.ui.screensaver']").get('library_linux')
        data = (ROOT / library).read_bytes()
        self.assertEqual(data[:4], b'\x7fELF')
        self.assertEqual(data[4], 1, 'ELF class must be 32-bit')
        self.assertEqual(data[5], 1, 'ELF data must be little-endian')
        machine, = struct.unpack_from('<H', data, 18)
        flags, = struct.unpack_from('<I', data, 36)
        self.assertEqual(machine, 40, 'ELF machine must be ARM')
        self.assertTrue(flags & 0x400, 'ELF must use the hard-float ABI')
        for symbol in (b'ADDON_Create', b'ADDON_GetTypeVersion', b'ADDON_GetTypeMinVersion'):
            self.assertIn(symbol, data)

    def test_assets_resolve(self):
        metadata = ET.parse(ROOT / 'addon.xml').getroot().find("extension[@point='xbmc.addon.metadata']")
        for asset in metadata.findall('assets/*'):
            self.assertTrue((ROOT / asset.text).is_file(), asset.text)

    def test_scene_data_and_window_ship(self):
        sld2_files = (
            'stars.bin', 'sky.bin', 'noise.bin', 'geodesic.bin',
            'planet.bin', 'rings.bin', 'moon.bin', 'clouds.bin',
            'nebula_ind.bin', 'nebula_bricks.bin', 'cluster_ind.bin', 'cluster_bricks.bin',
            'galaxy.bin', 'galaxies.bin', 'glyphs.bin',
        )
        for name in sld2_files:
            path = ROOT / 'resources/data' / name
            self.assertGreater(path.stat().st_size, 20, name)
            self.assertEqual(path.read_bytes()[:4], b'SLD2', f'{name} must carry SLD2 magic')
        self.assertTrue((ROOT / 'resources/data/CREDITS.txt').is_file())
        for removed in ('lens.bin', 'disk0.bin', 'disk1.bin', 'disk2.bin'):
            self.assertFalse((ROOT / 'resources/data' / removed).exists(), f'obsolete file {removed} must not ship')
        self.assertTrue((ROOT / 'resources/skins/Default/1080i/screensaver-starlight.xml').is_file())
        self.assertFalse((ROOT / 'resources/shaders').exists(), 'shader sources are embedded, not shipped')


if __name__ == '__main__':
    unittest.main()
