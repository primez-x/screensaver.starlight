"""Burn-in protection: every lit element keeps moving, on paths that do not repeat.

Failure cases:
- the background is not true black, so OLED pixels never switch off;
- a lit control is static apart from the shared scene drift, or moves only when
  ambient effects are on;
- a glide has no mirrored twin, so every launch starts in the same corner;
- two layers share a glide period, so the layout repeats;
- the clock path meets the event horizon, its orbits or its jets, or the horizon
  and its orbits leave the screen (the jets may run off the edge);
- the near stars do not twinkle, a star crosses the shadow, or no star carries a planet.
"""

import math
from pathlib import Path
import re
import unittest
import xml.etree.ElementTree as ET

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
SKIN = ROOT / "resources/skins/Default"
WINDOW = SKIN / "1080i/screensaver-starlight.xml"
SCREEN = (1920, 1080)
FLIP = {"x": "starlight.flipx", "y": "starlight.flipy"}


def pair(text):
    x, y = (float(value) for value in text.split(","))
    return x, y


class Scene:
    def __init__(self):
        self.root = ET.parse(WINDOW).getroot()
        self.parent = {child: node for node in self.root.iter() for child in node}
        self.by_id = {node.get("id"): node for node in self.root.iter("control")}

    def chain(self, control):
        """The control and its ancestor controls, innermost first."""
        node = control
        while node is not None:
            if node.tag == "control":
                yield node
            node = self.parent.get(node)

    def glides(self, control):
        """Always-on pulsing slides: they run whether ambient effects are on or off."""
        return [node for node in control.findall("animation")
                if node.get("effect") == "slide" and node.get("pulse") == "true"
                and "ambient" not in node.get("condition", "")]

    def amplitude(self, control, axis, skip=("100",)):
        """Half the travel on one axis from the default (unflipped) glides of the chain."""
        index = "xy".index(axis)
        total = 0.0
        for node in self.chain(control):
            if node.get("id") in skip:
                continue
            for glide in self.glides(node):
                if glide.get("condition", "").startswith("!"):
                    continue
                total += abs(pair(glide.get("end"))[index] - pair(glide.get("start"))[index]) / 2
        return total

    def offset(self, control):
        x = y = 0.0
        for node in self.chain(control):
            x += float(node.findtext("left", "0"))
            y += float(node.findtext("top", "0"))
        return x, y


class MotionTests(unittest.TestCase):
    def setUp(self):
        self.scene = Scene()

    def test_true_black_background(self):
        self.assertEqual(self.scene.root.findtext("backgroundcolor"), "FF000000")

    def test_every_lit_control_glides_without_ambient(self):
        checked = 0
        for control in self.scene.root.iter("control"):
            if control.get("type") != "image":
                continue
            visibility = " ".join(node.findtext("visible", "") for node in self.scene.chain(control))
            if "shower" in visibility or "comet" in visibility:
                continue  # comets and meteors cross the sky in seconds
            with self.subTest(control=control.get("id"), texture=control.findtext("texture")):
                self.assertGreaterEqual(self.scene.amplitude(control, "x"), 20)
                self.assertGreaterEqual(self.scene.amplitude(control, "y"), 12)
                checked += 1
        self.assertGreater(checked, 20)

    def test_every_glide_has_a_mirrored_start(self):
        for control in self.scene.root.iter("control"):
            if control.get("id") == "100":
                continue
            glides = self.scene.glides(control)
            for glide in glides:
                start, end = pair(glide.get("start")), pair(glide.get("end"))
                axis = "x" if start[1] == end[1] == 0 else "y"
                with self.subTest(control=control.get("id"), axis=axis):
                    self.assertTrue(start[0] == end[0] == 0 or start[1] == end[1] == 0)
                    condition = glide.get("condition")
                    plain = f"String.IsEmpty(Window.Property({FLIP[axis]}))"
                    self.assertIn(condition, (plain, "!" + plain))
                    twins = [other for other in glides if other is not glide
                             and other.get("condition").lstrip("!") == plain
                             and other.get("condition") != condition]
                    self.assertEqual(len(twins), 1)
                    twin = twins[0]
                    self.assertEqual((pair(twin.get("start")), pair(twin.get("end"))), (end, start))
                    self.assertEqual(twin.get("time"), glide.get("time"))

    def test_glide_periods_do_not_repeat(self):
        periods = []
        for control in self.scene.root.iter("control"):
            for glide in self.scene.glides(control):
                if not glide.get("condition", "").startswith("!"):
                    periods.append(int(glide.get("time")))
        self.assertGreaterEqual(len(periods), 10)
        self.assertEqual(len(periods), len(set(periods)))

    def hole_centre(self):
        hole = next(node for node in self.scene.root.iter("control")
                    if node.findtext("texture") == "horizon-base.png")
        left, top = self.scene.offset(hole)
        return left + int(hole.findtext("width")) / 2, top + int(hole.findtext("height")) / 2

    def orbits(self):
        """(tilt, loop control, R, r, centre offset c, body radius) for each star orbit round the hole."""
        centre = self.hole_centre()
        found = []
        for plane in self.scene.by_id["520"].findall("control"):
            tilt = math.radians(float(plane.find("animation[@effect='rotate']").get("end")))
            for body in plane.iter("control"):
                loop = body.find("animation[@loop='true']")
                if loop is None or body.findtext("texture") == "planet.png":
                    continue
                effects = loop.findall("effect")
                star = body if body.get("type") == "image" else next(
                    node for node in body.findall("control") if node.findtext("texture") == "sun.png")
                left, top = self.scene.offset(star)
                size = int(star.findtext("width")) / 2
                if body.get("type") == "group":  # the star's own planet widens the body
                    planet = body.find("control[@id]/animation[@loop='true']/effect")
                    size += abs(pair(planet.get("start"))[0]) + 5
                found.append((tilt, loop, abs(pair(effects[0].get("start"))[0]),
                              max(abs(pair(node.get("end"))[1]) for node in effects),
                              left + int(star.findtext("width")) / 2 - centre[0],
                              top + int(star.findtext("height")) / 2 - centre[1], size))
        return found

    def horizon_box(self):
        """Screen box of the horizon and its orbits at rest, before any glide."""
        hole = next(node for node in self.scene.root.iter("control")
                    if node.findtext("texture") == "horizon-base.png")
        left, top = self.scene.offset(hole)
        width = int(hole.findtext("width"))
        with Image.open(SKIN / "media/horizon-base.png") as image:
            scale = width / image.width
            box = image.getchannel("A").point(lambda a: 255 if a > 12 else 0).getbbox()
        box = [left + box[0] * scale, top + box[1] * scale, left + box[2] * scale, top + box[3] * scale]
        cx, cy = self.hole_centre()
        for tilt, _, radius_x, radius_y, offset_x, offset_y, size in self.orbits():
            self.assertEqual(offset_y, 0)
            for step in range(360):
                u = math.radians(step)
                x, y = offset_x + radius_x * math.cos(u), radius_y * math.sin(u)
                sx, sy = cx + x * math.cos(tilt) + y * math.sin(tilt), cy - x * math.sin(tilt) + y * math.cos(tilt)
                box = [min(box[0], sx - size), min(box[1], sy - size), max(box[2], sx + size), max(box[3], sy + size)]
        return box

    def test_clock_and_horizon_paths_never_meet_and_stay_on_screen(self):
        scene = self.scene
        drift = {axis: scene.amplitude(scene.by_id["100"], axis, skip=()) for axis in "xy"}
        hole = self.horizon_box()
        travel = {axis: scene.amplitude(scene.by_id["500"], axis) + drift[axis] for axis in "xy"}
        self.assertGreaterEqual(hole[0] - travel["x"], 0)
        self.assertLessEqual(hole[2] + travel["x"], SCREEN[0])
        self.assertGreaterEqual(hole[1] - travel["y"], 0)
        self.assertLessEqual(hole[3] + travel["y"], SCREEN[1])
        clock = scene.by_id["600"]
        left, top = scene.offset(clock)
        digits = [node for node in clock.findall("control") if "clock/" in node.findtext("texture")]
        right = left + max(float(node.findtext("left")) + float(node.findtext("width")) for node in digits)
        bottom = top + max(float(node.findtext("top")) + float(node.findtext("height"))
                           for node in clock.findall("control"))
        clock_travel = {axis: scene.amplitude(clock, axis) + drift[axis] for axis in "xy"}
        self.assertLessEqual(right + clock_travel["x"] + 40, hole[0] - travel["x"])
        jets = scene.by_id["501"]
        # Precession and jitter add up when ambient effects run; the axis rests at its plain tilt otherwise.
        turns = [(node.get("condition", ""), max(abs(float(node.get(key))) for key in ("start", "end")))
                 for node in jets.findall("animation[@effect='rotate']")]
        tilt = math.radians(max(sum(angle for condition, angle in turns if condition.startswith("!")),
                                max(angle for condition, angle in turns if not condition.startswith("!"))))
        for jet in jets.findall("control"):
            if jet.findtext("texture") != "jet.png":
                continue
            width, height = float(jet.findtext("width")), float(jet.findtext("height"))
            jet_left = scene.offset(jet)[0] + width / 2 - (height / 2 * math.sin(tilt) + width / 2 * math.cos(tilt))
            self.assertLessEqual(right + clock_travel["x"] + 40, jet_left - travel["x"])
        self.assertGreaterEqual(top - clock_travel["y"], 0)
        self.assertLessEqual(bottom + clock_travel["y"], SCREEN[1])

    def test_near_stars_twinkle_and_drift(self):
        stars = [node for node in self.scene.root.iter("control")
                 if node.findtext("texture", "").startswith("stars-near/")]
        self.assertGreaterEqual(len(stars), 10)
        rhythms = set()
        for star in stars:
            fades = [node for node in star.findall("animation")
                     if node.get("effect") == "fade" and node.get("pulse") == "true"
                     and "ambient" in node.get("condition", "")]
            drifts = [node for node in star.findall("animation")
                      if node.get("effect") == "slide" and "ambient" in node.get("condition", "")]
            with self.subTest(star=star.findtext("texture")):
                self.assertEqual(len(fades), 1)
                self.assertLess(int(fades[0].get("start")), int(fades[0].get("end")))
                self.assertLessEqual(int(fades[0].get("time")), 6000)
                self.assertEqual(len(drifts), 2)
            rhythms.add(fades[0].get("time"))
        self.assertEqual(len(rhythms), len(stars))

    def test_stars_orbit_the_horizon_and_one_carries_a_planet(self):
        orbits = self.orbits()
        self.assertGreaterEqual(len(orbits), 3)
        self.assertGreaterEqual(len({round(tilt, 3) for tilt, *_ in orbits}), 3)
        with Image.open(SKIN / "media/horizon-front.png") as image:
            box = image.getchannel("A").point(lambda a: 255 if a > 128 else 0).getbbox()
        shadow = max(box[2] - box[0], box[3] - box[1]) / 2
        loops = []
        for tilt, loop, radius_x, radius_y, offset_x, _, size in orbits:
            # The star never crosses the shadow, so it never needs to pass behind the hole.
            closest = min(math.hypot(offset_x + radius_x * math.cos(math.radians(step)),
                                     radius_y * math.sin(math.radians(step))) for step in range(360))
            self.assertGreater(closest, shadow + size)
            self.assertNotEqual(offset_x, 0)  # off-centre, so the hole is nearer one end of the orbit
            loops.append(loop)
        planets = [node for node in self.scene.by_id["520"].iter("control")
                   if node.findtext("texture") == "planet.png"]
        self.assertEqual(len(planets), 1)
        self.assertLessEqual(int(planets[0].findtext("width")), 12)
        host = self.scene.parent[planets[0]]
        self.assertIsNotNone(host.find("animation[@loop='true']"))
        loops.append(planets[0].find("animation[@loop='true']"))
        periods = set()
        for animation in loops:
            with self.subTest(period=animation.findall("effect")[0].get("time")):
                self.assertIn("ambient", animation.get("condition"))
                effects = animation.findall("effect")
                self.assertTrue(all(effect.get("type") == "slide" for effect in effects))
                # Each effect holds its end value, so one lap must end where the loop restarts.
                first = [sum(pair(effect.get("start"))[axis] for effect in effects) for axis in (0, 1)]
                last = [sum(pair(effect.get("end"))[axis] for effect in effects) for axis in (0, 1)]
                self.assertEqual(first, last)
            periods.add(max(int(node.get("delay", "0")) + int(node.get("time")) for node in effects))
        self.assertEqual(len(periods), len(loops))

if __name__ == "__main__":
    unittest.main()
