#!/usr/bin/env python3
"""Render neutral 1920x1080 XML layouts with Pillow, without a Kodi host.

Positions and textures come from the shipped window. Glides and orbits are
omitted, so each layer sits at the centre of its path. Constant rotations of
image controls remain, and fades, including group fades, are evaluated at
``--time`` seconds, so the horizon crossfade and the twinkles can be judged
frame by frame. --events samples a meteor shower rather than a timed frame.
This approximation cannot prove Kodi animation behaviour or GPU performance.
"""

import argparse
import math
from pathlib import Path
import re
import xml.etree.ElementTree as ET

from PIL import Image, ImageChops

ROOT = Path(__file__).resolve().parents[1]
SKIN = ROOT / "resources/skins/Default"


def render(style, *, events=False, clock=True, ambient=True, accent="F5C27A", accent2=None,
           accent3=None, time=0.0):
    properties = {"starlight.style": style, "starlight.clock": "true" if clock else "",
                  "starlight.ambient": "true" if ambient else "",
                  "starlight.shower": "3" if events and ambient and style == "deep" else ""}
    accent2 = accent2 or accent
    properties.update({"starlight.accent": "FF" + accent, "starlight.accent2": "FF" + accent2,
                       "starlight.accent3": "FF" + (accent3 or accent2)})
    window = ET.parse(SKIN / "1080i/screensaver-starlight.xml").getroot()
    clear = window.findtext("backgroundcolor", "FF000000")
    result = Image.new("RGBA", (1920, 1080), tuple(int(clear[n:n+2], 16) for n in (2, 4, 6, 0)))

    def visible(expression):
        if not expression or expression == "true":
            return True
        if " + " in expression:
            return all(visible(part) for part in expression.split(" + "))
        empty = re.fullmatch(r"String.IsEmpty\(Window.Property\(([^)]+)\)\)", expression)
        if empty:
            return not properties.get(empty[1], "")
        equal = re.fullmatch(r"String.IsEqual\(Window.Property\(([^)]+)\),([^)]+)\)", expression)
        if equal:
            return properties.get(equal[1], "") == equal[2]
        nonempty = re.fullmatch(r"!String.IsEmpty\(Window.Property\(([^)]+)\)\)", expression)
        if nonempty:
            return bool(properties.get(nonempty[1], ""))
        raise ValueError(f"Unsupported visibility condition: {expression}")

    def faded(node):
        """Opacity of the node's own fades at ``time``."""
        opacity = 1.0
        for animation in node.findall("animation"):
            if animation.get("effect") != "fade" or animation.text != "Conditional" \
                    or not visible(animation.get("condition")):
                continue
            start, end = float(animation.get("start")), float(animation.get("end"))
            phase = 0.0
            if animation.get("pulse") == "true":
                period = float(animation.get("time")) / 1000
                phase = (time % (2 * period)) / period
                phase = (1 - math.cos(math.pi * (2 - phase if phase > 1 else phase))) / 2
            opacity *= (start + (end - start) * phase) / 100
        return opacity

    def control(node, offset=(0, 0), inherited=1.0):
        if not visible(node.findtext("visible")):
            return
        left = offset[0] + int(node.findtext("left", "0"))
        top = offset[1] + int(node.findtext("top", "0"))
        if node.get("type") == "group":
            for child in node.findall("control"):
                control(child, (left, top), inherited * faded(node))
            return
        if node.get("type") != "image":
            raise ValueError(f"Unsupported control: {node.get('type')}")
        texture = node.findtext("texture").replace("$INFO[System.Time(hh)]", "10")
        texture = texture.replace("$INFO[System.Time(mm)]", "42")
        texture = texture.replace("$INFO[System.Date(d)]", "6").replace("$INFO[System.Date(mm)]", "12")
        with Image.open(SKIN / "media" / texture) as source:
            image = source.convert("RGBA").resize(
                (int(node.findtext("width")), int(node.findtext("height"))), Image.Resampling.LANCZOS)
        diffuse = node.findtext("colordiffuse")
        if diffuse:
            diffuse = re.sub(r"\$INFO\[Window.Property\(([^)]+)\)\]", lambda match: properties[match[1]], diffuse)
            channels = tuple(int(diffuse[n:n+2], 16) for n in (2, 4, 6, 0))
            image = ImageChops.multiply(image, Image.new("RGBA", image.size, channels))
        opacity = inherited * faded(node)
        if opacity < 1:
            image.putalpha(image.getchannel("A").point(lambda a: round(a * opacity)))
        rotations = [animation for animation in node.findall("animation")
                     if animation.get("effect") == "rotate"
                     and animation.get("start") == animation.get("end")]
        if rotations:
            layer = Image.new("RGBA", result.size)
            layer.alpha_composite(image, (left, top))
            for animation in rotations:
                cx, cy = (float(part) for part in animation.get("center").split(","))
                layer = layer.rotate(float(animation.get("end")), Image.Resampling.BICUBIC,
                                     center=(cx+offset[0], cy+offset[1]))
            result.alpha_composite(layer)
        else:
            result.alpha_composite(image, (left, top))

    for node in window.findall("controls/control"):
        control(node)
    return result.convert("RGB")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=Path("/tmp/starlight-screensaver"))
    parser.add_argument("--events", action="store_true", help="Include sample comet and meteor events")
    parser.add_argument("--accent", default="F5C27A")
    parser.add_argument("--accent2")
    parser.add_argument("--accent3")
    parser.add_argument("--time", type=float, nargs="*", default=[0.0], help="Fade sample times in seconds")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    for style, name in (("deep", "deep-field"), ("quiet", "quiet-sky")):
        for time in args.time:
            suffix = "" if len(args.time) == 1 else f"-{time:g}s"
            path = args.output / f"{name}{suffix}.png"
            render(style, events=args.events, accent=args.accent, accent2=args.accent2,
                   accent3=args.accent3, time=time).save(path)
            print(path)
