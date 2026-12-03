"""Starlight screensaver. Kodi animates the scene; Python schedules rare events."""

import random
import re
import time

import xbmc
import xbmcaddon
import xbmcgui


class StarlightWindow(xbmcgui.WindowXML):
    def __init__(self, *args):
        self.stopped = False
        self.ready = False

    def onInit(self):
        if self.stopped:
            self.close()
            return
        home = xbmcgui.Window(10000)
        accent = home.getProperty("Starlight.Theme.Accent").upper()
        second = home.getProperty("Starlight.Theme.Accent2").upper()
        peak = home.getProperty("Starlight.Theme.FocusGlow").upper()
        if not re.fullmatch(r"[0-9A-F]{6}", accent):
            accent = "F5C27A"
        if not re.fullmatch(r"[0-9A-F]{6}", second):
            second = accent
        if not re.fullmatch(r"[0-9A-F]{6}", peak):
            peak = second
        self.setProperty("starlight.accent", "FF" + accent)
        self.setProperty("starlight.accent2", "FF" + second)
        self.setProperty("starlight.accent3", "FF" + peak)
        addon = xbmcaddon.Addon()
        self.deep = addon.getSettingInt("style") == 0
        self.ambient = addon.getSettingBool("ambient_effects")
        self.setProperty("starlight.style", "deep" if self.deep else "quiet")
        self.setProperty("starlight.clock", "true" if addon.getSettingBool("show_clock") else "")
        self.setProperty("starlight.ambient", "true" if self.ambient else "")
        self.ready = True

    def stop(self):
        self.stopped = True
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
    monitor = ScreensaverMonitor(window)
    rng = random.Random()
    events = None
    try:
        window.show()
        while not window.stopped and not monitor.abortRequested():
            now = time.monotonic()
            if window.ready and window.ambient:
                if events is None:
                    events = {
                        "starlight.comet": {"interval": (150, 270) if window.deep else (240, 420),
                                            "duration": 12, "until": 0},
                    }
                    if window.deep:
                        events["starlight.shower"] = {"interval": (360, 600), "duration": 5, "until": 0}
                    for event in events.values():
                        event["next"] = now + rng.uniform(*event["interval"])
                for prop, event in events.items():
                    if event["until"] and now >= event["until"]:
                        window.clearProperty(prop)
                        event["until"] = 0
                    if now >= event["next"]:
                        choices = ("upper", "lower") if prop == "starlight.comet" else ("3", "4")
                        window.setProperty(prop, rng.choice(choices))
                        event["until"] = now + event["duration"]
                        event["next"] = now + rng.uniform(*event["interval"])
            if monitor.waitForAbort(0.25):
                break
    finally:
        for prop in ("starlight.comet", "starlight.shower"):
            window.clearProperty(prop)
        window.stop()


if __name__ == "__main__":
    run()
