"""Theme failures: empty or malformed Home colours, stale launch values,
missing secondary accents, untinted scene layers, and tinted installed icons.
"""
import unittest
from pathlib import Path
import xml.etree.ElementTree as ET

import test_runtime

ROOT = Path(__file__).resolve().parents[1]


class ThemeTests(unittest.TestCase):
    def test_launch_reads_and_validates_home_colours(self):
        launch = test_runtime.RuntimeTests().launch
        state = launch(duration=1, theme={'Starlight.Theme.Name': 'Orion',
                                         'Starlight.Theme.Accent': 'f3add1',
                                         'Starlight.Theme.Accent2': '9adce8',
                                         'Starlight.Theme.FocusGlow': '22d3ee'})
        self.assertEqual(state['props']['starlight.accent'], 'FFF3ADD1')
        self.assertEqual(state['props']['starlight.accent2'], 'FF9ADCE8')
        self.assertEqual(state['props']['starlight.accent3'], 'FF22D3EE')

    def test_empty_or_invalid_colours_use_event_horizon(self):
        for value in ('', '../red', 'F00', 'FFFFFFFF', 'red'):
            state = test_runtime.RuntimeTests().launch(duration=1, theme={'Starlight.Theme.Accent': value})
            self.assertEqual(state['props']['starlight.accent'], 'FFF5C27A')
            self.assertEqual(state['props']['starlight.accent2'], 'FFF5C27A')

    def test_horizon_nebula_and_glows_have_theme_bindings(self):
        tree = ET.parse(ROOT / 'resources/skins/Default/1080i/screensaver-starlight.xml')
        names = {'horizon-base.png', 'horizon-flow-a.png', 'horizon-flow-b.png', 'nebula.png',
                 'nebula-secondary.png', 'twinkle.png', 'comet.png', 'meteor.png',
                 'jet.png', 'jet-b.png', 'jet-lensed.png', 'knot.png'}
        seen = set()
        for control in tree.iter('control'):
            name = control.findtext('texture')
            if name in names:
                self.assertIn('Window.Property(starlight.accent', control.findtext('colordiffuse', ''), name)
                seen.add(name)
        self.assertEqual(seen, names)


if __name__ == '__main__':
    unittest.main()
