# Starlight screensaver

A Kodi binary screensaver (C++17, OpenGL ES 3) for the CoreELEC 32-bit ARM boxes. `main` holds the source. Branch `armv7` holds the installable build that `kodi.addons` publishes. Branch `voyage` holds the work on the next version, a flight through space. Do not publish from `voyage`.

## Source

- `src/Scene.h`, `src/Scene.cpp`: the scene as a pure function of time. Camera tour round the hole, hole and clock glides, disk flow phases, the 60 minute story (orbiting stars, captured small bodies, gas cloud, torn star, jet burst), story bodies as point lights, and the exposure rule. No Kodi or GL calls.
- `src/Paths.h`, `src/Paths.cpp`: light paths round the hole for a camera at any radius, hovering or falling: tables for the sky bend, the star images and the disk crossings. `tools/paths.py` is the reference.
- `src/Renderer.cpp`: GLES 3 draw passes. Sky, stars, disk, jet and story bodies draw as linear light into a 16-bit float target of at most 1080 lines. Glow, exposure and display curve follow in one pass to the screen. The clock draws at screen resolution.
- `src/Starlight.cpp`: Kodi instance, settings, the empty window under the screensaver dialog, GL state restore.
- `resources/shaders/`: GLSL ES 3.00 sources. CMake embeds the shaders that `CMakeLists.txt` lists; the package does not ship them. `common.glsl`, `lens.glsl` and `point.glsl` hold shared code: a line `// STARLIGHT_<NAME>` in a shader takes the file of that name. `planet.frag`, `nebula.frag`, `nebula_baked.frag`, `dust.frag`, `sun.frag`, `galaxy.frag` and `copy.frag` are look references for later stops of the flight; the build does not embed them yet.
- `tools/bake.py`: offline data bake (NumPy, Pillow, OpenEXR). Writes `resources/data/*.bin` and `src/Baked.h`. Commit both. Inputs and sources: the docstring and `resources/data/CREDITS.txt`.
- `tests/scene_test.cpp`, `tests/paths_test.cpp`: host checks for the scene and the light paths. The failure list sits at the top of each file. `tools/golden_paths.py` writes `tests/paths_golden.h` from `tools/paths.py`.
- `tests/run.py`: manifest and data checks, then the host build and `ctest`.
- `tests/frames.cpp`: the host program `starlight_frames`. The program draws a frame file, or the scene of a launch at one time, with the renderer of the add-on, and writes the display image and the scene light.

## Rules

- Keep the physics real. Light paths come from `src/Paths.cpp` (Schwarzschild, in the frame of free fall from rest at infinity). Do not add an effect that cannot exist near a black hole.
- OLED care: true black background, every lit element moves, no two glides share a rhythm, the hole spreads over the travel area inside 10 minutes, each glide turns smoothly, each launch starts at a random place. The camera exposes for a mean light that the scene sets. Add a check to `tests/scene_test.cpp` before a change to motion, story or exposure code.
- The scene must never give a camera that cannot exist (a hover at or inside the horizon, the speed of light): `Paths` throws for such a camera. `Starlight.cpp` catches the exception, logs the cause once and stops the draw.
- The camera stays out of the disk between 6 and 32 hole masses.
- Story bodies show only to a camera that hovers outside `BodyRange`: the point lens of the body shader fails closer in.
- Story periods divide 3600 seconds, and orbit periods follow Kepler's third law with `DiskRate`.
- With Ambient effects off, the gas stands still and the story stops. The camera goes on.
- The disk colour follows `theme_accent`; the gas cloud and the jet follow `theme_accent2` (hidden settings, six hex digits). Empty values give Event Horizon gold.
- Every shader compiles as `#version 300 es`. The boxes do not filter 32-bit float textures: read such a table with `texelFetch` and blend the entries in the shader.
- Draw only in Kodi's blended pass. `Render()` returns at once when the depth mask is on.
- Release every GL object in `Stop()`.
- Keep GL state readbacks out of the frame path. The light meter goes through a pixel buffer and is read two frames later.
- `Renderer::Init` must reject a data file whose header or size differs from `Baked.h`.

## Build and verify

- Host checks: `python3 tests/run.py`.
- Host frames: configure with `-DSTARLIGHT_BUILD_ADDON=OFF -DSTARLIGHT_BUILD_FRAMES=ON` (needs the EGL and GLES 3 development files), then run `starlight_frames <data folder> scene <seed> <seconds> <width> <height> <prefix>`. The header of `tests/frames.cpp` describes the frame file form and the output.
- CoreELEC build: `tools/stage_armv7.sh <armv7 worktree>` (toolchain file `cmake/coreelec-arm.cmake`). Commit and push `armv7` after `main`.
- Development build: add `-DSTARLIGHT_DEV=ON`. The build logs missed frames, exposure and mean light per 600 frames and reads `/tmp/starlight-dev.txt` (`<seed> <start seconds> <time scale> <target scale>`). A time scale of 0 holds the scene at the start time.
- On a box: `System.FPS` must stay at 60 with a 1080p GUI. Check missed frames, Kodi memory across several starts and stops, and the return to the previous window on input.
- Raise the add-on version and update news when shipped behaviour changes. Follow `kodi.addons/VERSIONING.md`.
- Never commit, push or deploy from a delegated task.
