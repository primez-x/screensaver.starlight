"""Starlight screensaver. Kodi animates the scene; Python schedules rare events."""

import time

import xbmc
import xbmcaddon
import xbmcgui

_HEX = frozenset("0123456789ABCDEF")


def _colour(value, fallback):
    return value if len(value) == 6 and _HEX.issuperset(value) else fallback


class StarlightWindow(xbmcgui.WindowXML):
    def __init__(self, *args):
        self.stopped = False
        self.shown = False

    def configure(self, addon, rng):
        """Set every scene property before show() so the first frame is complete."""
        home = xbmcgui.Window(10000)
        accent = _colour(home.getProperty("Starlight.Theme.Accent").upper(), "F5C27A")
        second = _colour(home.getProperty("Starlight.Theme.Accent2").upper(), accent)
        peak = _colour(home.getProperty("Starlight.Theme.FocusGlow").upper(), second)
        self.setProperty("starlight.accent", "FF" + accent)
        self.setProperty("starlight.accent2", "FF" + second)
        self.setProperty("starlight.accent3", "FF" + peak)
        self.deep = addon.getSettingInt("style") == 0
        self.ambient = addon.getSettingBool("ambient_effects")
        self.setProperty("starlight.style", "deep" if self.deep else "quiet")
        self.setProperty("starlight.clock", "true" if addon.getSettingBool("show_clock") else "")
        self.setProperty("starlight.ambient", "true" if self.ambient else "")
        # Start the glides from a random corner, so short sessions spread panel wear.
        self.setProperty("starlight.flipx", rng.choice(("", "true")))
        self.setProperty("starlight.flipy", rng.choice(("", "true")))

    def stop(self):
        """Close once. Kodi's close() goes back from the window saved by show()."""
        self.stopped = True
        if self.shown:
            self.shown = False
            self.close()

    def onAction(self, action):
        self.stop()

    def onClick(self, control_id):
        self.stop()


class ScreensaverMonitor(xbmc.Monitor):
    def __init__(self, window):
        super().__init__()
        self.window = window

    def onScreensaverDeactivated(self):
        self.window.stop()

    def onDPMSActivated(self):
        self.window.stop()


def run():
    addon = xbmcaddon.Addon()
    window = StarlightWindow("screensaver-starlight.xml", addon.getAddonInfo("path"),
                             "Default", "1080i")
    import random
    rng = random.Random()
    window.configure(addon, rng)
    monitor = ScreensaverMonitor(window)
    events = {}
    try:
        window.show()
        window.shown = True
        next_deadline = 0.0
        if window.ambient:
            events["starlight.comet"] = {"interval": (150, 270) if window.deep else (240, 420),
                                         "duration": 12, "until": 0}
            if window.deep:
                events["starlight.shower"] = {"interval": (360, 600), "duration": 5, "until": 0}
            now = time.monotonic()
            for event in events.values():
                event["next"] = now + rng.uniform(*event["interval"])
        while not window.stopped and not monitor.abortRequested():
            if events:
                now = time.monotonic()
                if now >= next_deadline:
                    for prop, event in events.items():
                        if event["until"] and now >= event["until"]:
                            window.clearProperty(prop)
                            event["until"] = 0
                        if now >= event["next"]:
                            choices = ("upper", "lower") if prop == "starlight.comet" else ("3", "4")
                            window.setProperty(prop, rng.choice(choices))
                            event["until"] = now + event["duration"]
                            event["next"] = now + rng.uniform(*event["interval"])
                    next_deadline = min(deadline for event in events.values()
                                        for deadline in (event["next"], event["until"]) if deadline)
            if monitor.waitForAbort(0.1):
                break
    finally:
        for prop, event in events.items():
            if event["until"]:
                window.clearProperty(prop)
        window.stop()


if __name__ == "__main__":
    run()
