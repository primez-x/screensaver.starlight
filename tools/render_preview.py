#!/usr/bin/env python3
"""Render neutral 1920x1080 XML layouts with Pillow, without a Kodi host.

Positions and textures come from the shipped window. Motion and pulse opacity
are omitted. Constant texture rotations remain. --events samples a comet and
three meteors together for comparison with round 51, rather than a timed frame.
This approximation cannot prove Kodi animation behaviour or GPU performance.
"""

import argparse
from pathlib import Path
import re
import xml.etree.ElementTree as ET

from PIL import Image, ImageChops

ROOT = Path(__file__).resolve().parents[1]
SKIN = ROOT / "resources/skins/Default"


def render(style, *, events=False, clock=True, ambient=True, accent="F5C27A", accent2=None):
    properties = {"starlight.style": style, "starlight.clock": "true" if clock else "",
                  "starlight.ambient": "true" if ambient else "",
                  "starlight.comet": "upper" if events and ambient else "",
                  "starlight.shower": "3" if events and ambient and style == "deep" else ""}
    accent2 = accent2 or accent
    properties.update({"starlight.accent": "FF" + accent, "starlight.accent2": "FF" + accent2,
                       "starlight.accent3": "FF" + accent2})
    window = ET.parse(SKIN / "1080i/screensaver-starlight.xml").getroot()
    clear = window.findtext("backgroundcolor", "FF000000")
    result = Image.new("RGBA", (1920, 1080), tuple(int(clear[n:n+2], 16) for n in (2, 4, 6, 0)))

    def visible(expression):
        if not expression or expression == "true":
            return True
        equal = re.fullmatch(r"String.IsEqual\(Window.Property\(([^)]+)\),([^)]+)\)", expression)
        if equal:
            return properties.get(equal[1], "") == equal[2]
        nonempty = re.fullmatch(r"!String.IsEmpty\(Window.Property\(([^)]+)\)\)", expression)
        if nonempty:
            return bool(properties.get(nonempty[1], ""))
        raise ValueError(f"Unsupported visibility condition: {expression}")

    def control(node, offset=(0, 0)):
        if not visible(node.findtext("visible")):
            return
        left = offset[0] + int(node.findtext("left", "0"))
        top = offset[1] + int(node.findtext("top", "0"))
        if node.get("type") == "group":
            for child in node.findall("control"):
                control(child, (left, top))
            return
        if node.get("type") != "image":
            raise ValueError(f"Unsupported control: {node.get('type')}")
        texture = node.findtext("texture").replace("$INFO[System.Time(hh)]", "10")
        texture = texture.replace("$INFO[System.Time(mm)]", "42")
        with Image.open(SKIN / "media" / texture) as source:
            image = source.convert("RGBA").resize(
                (int(node.findtext("width")), int(node.findtext("height"))), Image.Resampling.LANCZOS)
        diffuse = node.findtext("colordiffuse")
        if diffuse:
            diffuse = re.sub(r"\$INFO\[Window.Property\(([^)]+)\)\]", lambda match: properties[match[1]], diffuse)
            channels = tuple(int(diffuse[n:n+2], 16) for n in (2, 4, 6, 0))
            image = ImageChops.multiply(image, Image.new("RGBA", image.size, channels))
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
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    for style, name in (("deep", "deep-field"), ("quiet", "quiet-sky")):
        path = args.output / f"{name}.png"
        render(style, events=args.events, accent=args.accent, accent2=args.accent2).save(path)
        print(path)
