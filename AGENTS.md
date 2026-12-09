# Starlight screensaver

A Kodi binary screensaver (C++17, OpenGL ES 3) for the CoreELEC 32-bit ARM boxes. `main` holds the source. Branch `armv7` holds the installable build that `kodi.addons` publishes. Branch `voyage` holds the work on the next version, a flight through space. Do not publish from `voyage`.

## Source

- `src/Journey.h`, `src/Journey.cpp`: the camera path of the hour. Stops at objects (ringed planet, nebula, hole four times, star cluster, galaxy view, red supergiant) with keys in the frame of each object, and straight flights between the stops. Places are parsecs, in doubles. No Kodi or GL calls.
- `src/Scene.h`, `src/Scene.cpp`: the scene as a pure function of time. What the camera of the journey sees: view axes with the glide of the look target, the hole view, disk flow phases, the 60 minute story (orbiting stars, captured small bodies, gas cloud, torn star, jet burst), story bodies as point lights, the far disk as one point of light, the ringed planet with moons, the Sun, the nebula with the star group, the star cluster with the dust, the red supergiant, the galaxy view with the handover from the sky map, the clock glide and the exposure rule. No Kodi or GL calls.
- `src/Vector.h`: vectors in 32-bit floats for the renderer and in doubles for the camera path.
- `src/Paths.h`, `src/Paths.cpp`: light paths round the hole for a camera at any radius, hovering or falling: tables for the sky bend, the star images and the disk crossings. `tools/paths.py` is the reference.
- `src/Renderer.cpp`: GLES 3 draw passes. Sky, stars, disk, jet and story bodies draw as linear light into a 16-bit float target of at most 1080 lines. Glow, exposure and display curve follow in one pass to the screen. The clock draws at screen resolution.
- `src/Starlight.cpp`: Kodi instance, settings, the empty window under the screensaver dialog, GL state restore.
- `resources/shaders/`: GLSL ES 3.00 sources. CMake embeds the shaders that `CMakeLists.txt` lists; the package does not ship them. `common.glsl`, `lens.glsl`, `point.glsl` and `nebula.glsl` hold shared code: a line `// STARLIGHT_<NAME>` in a shader takes the file of that name. `nebula.frag` is the exact form of the nebula, the reference for `nebula_baked.frag`; the build does not embed the exact form.
- `tools/bake.py`: offline data bake (NumPy, Pillow, OpenEXR). Writes `resources/data/*.bin` and `src/Baked.h`. Commit both. Inputs and sources: the docstring and `resources/data/CREDITS.txt`.
- `tests/scene_test.cpp`, `tests/journey_test.cpp`, `tests/paths_test.cpp`: host checks for the scene, the camera path and the light paths. The failure list sits at the top of each file. `tools/golden_paths.py` writes `tests/paths_golden.h` from `tools/paths.py`.
- `tests/run.py`: manifest and data checks (file sizes, the row order of the star file), then the host build and `ctest`.
- `tests/frames.cpp`: the host program `starlight_frames`. The program draws a frame file, the scene of a launch at one time of the hour, or a clip of raw frames, with the renderer of the add-on.

## Rules

- Keep the physics real. Light paths come from `src/Paths.cpp` (Schwarzschild, in the frame of free fall from rest at infinity). Do not add an effect that cannot exist near a black hole.
- OLED care: true black background, every lit element moves, no two glides share a rhythm, the look target spreads over the travel area inside 10 minutes, each glide turns smoothly, each launch starts at a random time of the hour. The camera exposes for a mean light that the scene sets. Add a check to `tests/scene_test.cpp` or `tests/journey_test.cpp` before a change to motion, story or exposure code.
- The camera path: the first two keys of a stop face the stop before, and the last two keys face the stop after (`Auto`). A flight then runs on the line through both objects. Keep the ranges on the log scale of the keys; a place in parsecs has 1e-5 parsecs per 50 hole masses.
- On a flight the lens treats the camera as a camera that hovers: no aberration from the flight speed.
- Far from the hole: the disk gives way to one point of light between `DiskNear` and `DiskFar`, the story bodies end at `BodyFar`, and the frame holds no hole beyond `HoleFar`.
- Story events play while the camera is at the hole: `ShowerStart`, `CloudStart`, `ArrivalStart` and `DisruptionStart` follow the time marks of the four visits.
- The fall ends the hour. The camera stands still at `FallFrom`, lets go over `ReleaseSeconds`, and falls freely. The path is the true free fall of a hole of four million Suns. The film speed is a choice: `FilmSpeed` times the radius in hole masses against the camera's own time. State a change of that speed in `Journey.h`. `Falling()` in `Paths` gives the lens state for the share of the free-fall speed, so the picture fits the motion.
- In the fall the view holds the path (`steady`) and lifts off the hole by the curve in `FallView()`. The fall line points at the Milky Way: inside the horizon the sky behind the hole shows as a band over the edge of the shadow. Check that band in host frames after a change to the disk tilt or to the keys of Hole IV.
- The scene is black from `SeamStart` to the end of the hour, and a frame of that seam holds no hole. The clock stays lit.
- Story bodies and the jet burst draw along straight view rays: both fade out where the camera comes inside `BodyRange`.
- The ringed planet is Saturn as the planet stood in 2021, with the Sun as the star and four real moons (`Moons` in `Scene.h`: real orbits, sizes and periods). The planet and the moons turn at `PlanetLapse` times real time, and start each hour from the same places. The hour starts in the shadow of the planet.
- A globe draws as a disc from `GlobeDisc` pixels of radius and as one point of light below `GlobePoint`; between the two both share the light. Measure `PlanetPoint` again from the disc pass after a change to the planet maps or to the leave direction.
- The Sun is a free point of light at the origin. `SunShare` hides the Sun behind the globe and dims the Sun behind the rings with `baked::RingDepth`. The Sun ends at `SunFar`, where every catalogue star is brighter.
- Surface maps hold bytes on a square-root scale (`coded` in `tools/bake.py`); `planet.frag` squares each texel.
- The nebula: `tools/bake.py` marches the gas column from each place to the star group once (`nebula.bin`). `nebula_baked.frag` takes the density with the fine filaments from the cloud noise (`clouds.bin`) at run time and the column from the volume. Keep `density()` in `nebula.glsl` and `nebula_density()` in `tools/bake.py` equal, and bake again after a change to either.
- A cloud (the nebula, the dust of the star cluster) marches at half the size of the scene with 64 steps. Each pixel shifts the steps, and a blur of `CloudBlur` pixels joins the pixels. Without that blur the shift shows as a weave in the cloud. The frame holds one cloud at a time. Against a march of 1024 steps at full size the nebula differs by 13% of the light (RMS) and the dust by 5%; 128 steps halve the difference of the nebula.
- The nebula shows at full light inside `NebulaNear` radii and is gone beyond `NebulaFar`. The key of the nebula stop at 620 s is the view that the design round locked.
- The star file holds the members of the star cluster first, the brightest member first, then the other stars in the order of their light as seen from the Sun. `field.vert` gives the rows below `baked::ClusterMembers` the light cap `ClusterCap`; every other star keeps `StarCap`, so a star that the route passes does not flash. The Quiet sky style draws the first quarter of the rows. `tests/run.py` checks the order.
- The star cluster is the Pleiades. The bake moves the catalogue members to the distance of the cluster and adds model members. The stop stands at `baked::ClusterCentre`. `dust.frag` draws the dust, lit by the `ClusterLamps` brightest members (`baked::ClusterStars`); the 12 brightest members show a glare. The dust shows at full light inside `ClusterNear` radii and is gone beyond `ClusterFar`. The red supergiant stands 25 radii from the cluster: keep `ClusterFar` below that distance, or the dust pass runs through that stop.
- The galaxy view: the camera rises 15 kiloparsecs over the plane of the Milky Way and comes back. `HandoverAt` gives the rule by the height over the plane: the model of the galaxy (`galaxy.frag`, a top view map of the disk as a thin slab) takes over from the sky map between `SkyLow` and `SkyHigh`, the far galaxies (`galaxies.bin`, free points) take over from the catalogue stars between `StarsLow` and `StarsHigh`, and the camera opens up from `OpenLow` to `OpenHigh`. Every other stop stays below 150 parsecs: keep `SkyLow` and `StarsLow` above that height, and `OpenLow` at or above `SkyHigh`.
- The opening is a gain on every light of the frame (`Handover::open`), not a larger exposure, for two reasons. The view from the top needs an exposure of 59, just under `ExposureCap`. With that exposure the faint outer disk falls under the smallest normal value of the 16-bit float scene target. The exposure rule then brings the frame to 3% mean light.
- The Quiet sky style dims the sky map, the model of the galaxy and the far galaxies by the same factor: the galaxy from outside looks the same in both styles.
- `galaxy.frag` reads the map with `textureLod`: the loops give no screen derivatives. The far galaxies and the model draw under the stars.
- The red supergiant is a star of the catalogue (`baked::Supergiant`, written by the bake). The stop stands at the place of that row. Near the star `sun.frag` draws the disc, and `field.vert` takes the same share off the point of that row, so the star never shows twice. At the full disc the camera exposes for 5% mean light.
- A pass that draws inside a scissor box must give black at the edge of the box. The outer gas of the star reaches 10 radii for that reason.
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
- Host frames: configure with `-DSTARLIGHT_BUILD_ADDON=OFF -DSTARLIGHT_BUILD_FRAMES=ON` (needs the EGL and GLES 3 development files), then run `starlight_frames <data folder> scene <seed> <hour> <width> <height> <prefix>` for one frame or `starlight_frames <data folder> clip <seed> <hour> <seconds> <rate> <width> <height> <file>` for raw video frames. The header of `tests/frames.cpp` describes the frame file form and the output.
- CoreELEC build: `tools/stage_armv7.sh <armv7 worktree>` (toolchain file `cmake/coreelec-arm.cmake`). Commit and push `armv7` after `main`.
- Development build: add `-DSTARLIGHT_DEV=ON`. The build logs missed frames, exposure and mean light per 600 frames and reads `/tmp/starlight-dev.txt` (`<seed> <start seconds> <time scale> <target scale>`). A time scale of 0 holds the scene at the start time.
- On a box: `System.FPS` must stay at 60 with a 1080p GUI. Check missed frames, Kodi memory across several starts and stops, and the return to the previous window on input.
- Run a box test only while the screensaver of the box is active: then nobody uses the box. A check for an active player is not enough, because a viewer can start a video seconds later. A test takes the screen and closes open dialogs.
- Do not run a build on a box through a pass that takes seconds per frame. The nebula takes 4 to 6 seconds per frame on the Mali-G52 until the speed work is done, and the dust of the star cluster costs half of the nebula on the host. The galaxy model costs 32 to 54 ms per frame on the host, more than the dust. A frame that slow blocks Kodi, and the Kodi build of the boxes then drops the AFBC scanout of the GUI until Kodi restarts. Check the cost of a new pass on the host first, and freeze a box test at a time of the hour without that pass.
- Raise the add-on version and update news when shipped behaviour changes. Follow `kodi.addons/VERSIONING.md`.
- Never commit, push or deploy from a delegated task.
