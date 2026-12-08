# Starlight screensaver

A Kodi binary screensaver (C++17, OpenGL ES 3) for the CoreELEC 32-bit ARM boxes. `main` holds the source. Branch `armv7` holds the installable build that `kodi.addons` publishes.

## Source

- `src/Scene.h`, `src/Scene.cpp`: the scene as a pure function of time. Camera path, hole and clock glides, disk flow phases, and the 60 minute story (orbiting stars, captured small bodies, gas cloud, torn star, jet burst). No Kodi or GL calls.
- `src/Renderer.cpp`: GLES 3 draw passes. Sky mesh, disk and soft gas draw into a 10-bit target of at most 1080 lines. One pass scales the target to the screen and dithers. Stars, bodies and the clock draw at screen resolution.
- `src/Starlight.cpp`: Kodi instance, settings, the empty window under the screensaver dialog, GL state restore.
- `resources/shaders/`: GLSL ES 3.00 sources. CMake embeds the shaders; the package does not ship them.
- `tools/bake.py`: offline data bake (NumPy, Pillow, OpenEXR). Writes `resources/data/*.bin` and `src/Baked.h`. Commit both. Inputs and sources: the docstring and `resources/data/CREDITS.txt`.
- `tests/scene_test.cpp`: host checks for motion, burn-in and story rules. The failure list sits at the top of the file.
- `tests/run.py`: manifest and data checks, then the host build and `ctest`.

## Rules

- Keep the physics real. Light paths come from the Schwarzschild table in `skin.starlight/tools/render_cosmos.py`. Do not add an effect that cannot exist near a black hole.
- OLED care: true black background, every lit element moves, no two glides share a rhythm, the hole spreads over the travel area inside 10 minutes, each glide turns smoothly, each launch starts at a random place. Add a check to `tests/scene_test.cpp` before a change to motion or story code.
- Story periods divide 3600 seconds, and orbit periods follow Kepler's third law with `DiskRate`.
- With Ambient effects off, only the drift of sky, hole and clock remains.
- The disk colour follows `theme_accent`; the gas cloud and the jet follow `theme_accent2` (hidden settings, six hex digits). Empty values give Event Horizon gold.
- Draw only in Kodi's blended pass. `Render()` returns at once when the depth mask is on.
- Release every GL object in `Stop()`.
- Keep GL state readbacks out of the frame path.
- `Renderer::Init` must reject a data file whose header or size differs from `Baked.h`.

## Build and verify

- Host checks: `python3 tests/run.py`.
- CoreELEC build: `tools/stage_armv7.sh <armv7 worktree>` (toolchain file `cmake/coreelec-arm.cmake`). Commit and push `armv7` after `main`.
- Development build: add `-DSTARLIGHT_DEV=ON`. The build logs missed frames per 600 frames and reads `/tmp/starlight-dev.txt` (`<seed> <start seconds> <time scale> <target scale>`).
- On a box: `System.FPS` must stay at 60 with a 1080p GUI. Check missed frames, Kodi memory across several starts and stops, and the return to the previous window on input.
- Raise the add-on version and update news when shipped behaviour changes. Follow `kodi.addons/VERSIONING.md`.
- Never commit, push or deploy from a delegated task.
