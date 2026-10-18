# Starlight screensaver

- Keep all assets and the window inside this add-on.
- Use the approved round 51 design and Kodi source as references.
- Use XML animations for scene motion. Use Python only for rare event schedules and lifecycle control.
- Preserve whole-scene drift when Ambient effects is disabled.
- Build textures with `python3 tools/build_textures.py`. Pillow is a development dependency only.
- Verify with `python3 -m unittest discover -s tests` and `git diff --check`.
- Render both styles with `python3 tools/render_preview.py --output /tmp/starlight-screensaver`.
- Check smoothness, GPU load and input exit on Kodi before release.
- Raise the add-on version and update news when shipped behaviour changes.
- Never commit, push or deploy from a delegated task.
