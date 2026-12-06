# Starlight screensaver

- Keep all assets and the window inside this add-on.
- Use the approved round 51 layout, the ray-traced 1.3.0 scene and Kodi source as references.
- Use XML animations for scene motion. Use Python only for rare event schedules and lifecycle control.
- Preserve whole-scene drift when Ambient effects is disabled.
- Master art lives in `tools/art`. Render it with `python3 <skin.starlight>/tools/render_cosmos.py --screensaver .` (NumPy and Pillow, offline). Commit the masters.
- Build textures with `python3 tools/build_textures.py`. The builder only copies masters and draws clock glyphs, so builds are byte-identical with Pillow alone.
- Keep the horizon base layer static: only the flow and core overlays fade, so the shadow never shows stars through it.
- Verify with `python3 -m unittest discover -s tests` and `git diff --check`.
- Render both styles with `python3 tools/render_preview.py --output /tmp/starlight-screensaver`.
- Check smoothness, GPU load and input exit on Kodi before release. `System.FPS` during the screensaver must stay at 60.
- Raise the add-on version and update news when shipped behaviour changes.
- Never commit, push or deploy from a delegated task.
