"""Exercise the complete entry point with a controlled Kodi host.

Failure cases: input or deactivation leaves the dialog open; shutdown hangs;
deactivation before onInit reopens the window; timers overlap or repeat events;
Quiet sky starts showers, a disabled ambient setting starts an event, or every
launch starts the glides in the same corner.
The host models callbacks and properties. A real Kodi host must prove GPU behaviour.
"""

from pathlib import Path
import random
import runpy
from types import ModuleType
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]


class RuntimeTests(unittest.TestCase):
    def launch(self, *, style=0, ambient=True, clock=True, duration=1000, stop="abort", theme=None,
               seed=17):
        state = {"now": 0.0, "changes": [], "closed": 0, "props": {}}
        xbmc, addon_api, gui = (ModuleType(name) for name in ("xbmc", "xbmcaddon", "xbmcgui"))

        class Window:
            def __new__(cls, *args):
                state["args"] = args
                state["window"] = object.__new__(cls)
                return state["window"]

            def setProperty(self, key, value):
                state["props"][key] = value
                state["changes"].append((state["now"], key, value))

            def clearProperty(self, key):
                self.setProperty(key, "")

            def onInit(self):
                pass

            def show(self):
                if stop == "before_init":
                    state["monitor"].onScreensaverDeactivated()
                self.onInit()

            def close(self):
                state["closed"] += 1

        class Monitor:
            def __init__(self):
                state["monitor"] = self

            def abortRequested(self):
                return state["now"] >= duration

            def waitForAbort(self, delay):
                state["now"] += delay
                if state["now"] >= duration and stop == "deactivate":
                    self.onScreensaverDeactivated()
                if state["now"] >= duration and stop == "input":
                    state["window"].onAction(object())
                return stop == "abort" and self.abortRequested()

        class Addon:
            def getAddonInfo(self, key):
                return str(ROOT) if key == "path" else "screensaver.starlight"

            def getSettingInt(self, key):
                return style

            def getSettingBool(self, key):
                return {"show_clock": clock, "ambient_effects": ambient}[key]

        gui.Window = lambda number: type("Home", (), {"getProperty": lambda self, key: (theme or {}).get(key, "")})()
        xbmc.Monitor, gui.WindowXML, addon_api.Addon = Monitor, Window, Addon
        with patch.dict("sys.modules", {"xbmc": xbmc, "xbmcgui": gui, "xbmcaddon": addon_api}), \
                patch("time.monotonic", side_effect=lambda: state["now"]), \
                patch("random.Random", return_value=random.Random(seed)):
            runpy.run_path(str(ROOT / "default.py"), run_name="__main__")
        self.assertEqual(state["closed"], 1)
        self.assertEqual(state["args"], ("screensaver-starlight.xml", str(ROOT), "Default", "1080i"))
        return state

    def test_input_deactivation_and_abort_close(self):
        for stop in ("input", "deactivate", "abort", "before_init"):
            with self.subTest(stop=stop):
                state = self.launch(duration=1, stop=stop)
                self.assertLessEqual(state["now"], 1.25)

    def test_deep_field_events_do_not_overlap(self):
        state = self.launch(duration=2000)
        for key, minimum, maximum, lifetime in (("starlight.comet", 150, 270, 12),
                                                ("starlight.shower", 360, 600, 5)):
            active = [(now, value) for now, prop, value in state["changes"] if prop == key and value]
            self.assertGreaterEqual(len(active), 2)
            for (before, _), (after, _) in zip(active, active[1:]):
                self.assertGreaterEqual(after - before, minimum)
                self.assertLessEqual(after - before, maximum + 0.25)
            for start, value in active:
                ends = [now for now, prop, text in state["changes"]
                        if prop == key and not text and now > start]
                self.assertTrue(ends)
                self.assertAlmostEqual(ends[0] - start, lifetime, delta=0.25)
        showers = [value for _, key, value in state["changes"] if key == "starlight.shower" and value]
        self.assertTrue(set(showers) <= {"3", "4"})

    def test_quiet_sky_has_only_comets(self):
        state = self.launch(style=1, duration=2000, clock=False)
        self.assertEqual(state["props"]["starlight.style"], "quiet")
        self.assertEqual(state["props"]["starlight.clock"], "")
        self.assertFalse(any(key == "starlight.shower" and value
                             for _, key, value in state["changes"]))
        self.assertTrue(any(key == "starlight.comet" and value
                            for _, key, value in state["changes"]))

    def test_ambient_off_keeps_events_disabled(self):
        state = self.launch(ambient=False, duration=2000)
        self.assertEqual(state["props"]["starlight.ambient"], "")
        self.assertFalse(any(key in {"starlight.shower", "starlight.comet"} and value
                             for _, key, value in state["changes"]))

    def test_each_launch_picks_a_glide_start_corner(self):
        corners = set()
        for seed in range(12):
            for ambient in (True, False):
                state = self.launch(duration=1, seed=seed, ambient=ambient)
                first = {key: value for now, key, value in state["changes"] if now == 0}
                corners.add((first["starlight.flipx"], first["starlight.flipy"]))
        self.assertEqual(corners, {("", ""), ("", "true"), ("true", ""), ("true", "true")})


if __name__ == "__main__":
    unittest.main()
