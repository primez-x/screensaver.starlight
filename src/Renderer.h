#pragma once
#include "Paths.h"
#include "Scene.h"
#include <array>
#include <cstdint>
#include <string>
#include <vector>
namespace starlight
{
// The clock and date as text. An empty `hours` hides the clock.
struct ClockText { std::string hours, minutes, day; int month = 0; };
// Draws one Frame with OpenGL ES 3. Call every method on the thread that owns Kodi's GL context.
//
// The scene draws as linear light into an R11F_G11F_B10F target of at most 1080 lines: sky, stars, disk,
// jet, planet, moons, nebula, the close star and point lights. At 1080p, glow, exposure and display curve
// finish directly to the screen; at 4K, tone mapping writes a 1080p 10-bit target and a single-tap upscale
// pass applies 4K dithering in the same render pass as the native 4K clock.
class Renderer
{
public:
  ~Renderer() { Release(); }
  // Optional directory for caching compiled GLES program binaries (speeds up repeat activations).
  void SetCacheDir(const std::string& path) { m_cacheDir = path; }
  // Validates every baked data header and builds core GL objects; stop-specific assets and shaders load lazily.
  bool Init(const std::string& dataFolder, bool orbitOnly = false);
  // Draws into the rectangle (x, y, width, height) of the screen framebuffer. `seconds` is the time since
  // the frame before. False: the renderer cannot draw, and Error() names the cause.
  bool Draw(const Frame& frame, const Settings& settings, const ClockText& clock, float seconds, int x, int y, int width, int height);
  void Release();
  // The framebuffer that receives the finished frame. Init() records the bound one.
  void Screen(int framebuffer) { m_screen = framebuffer; }
  const std::string& Error() const { return m_error; }
  float Exposure() const { return m_exposure; }                // exposure of the last frame
  float Mean() const { return m_mean; }                        // last value of the light meter: mean light of a finished frame
  unsigned SceneTexture() const { return m_scene.texture; }    // scene light of the last frame, before glow and exposure
private:
  struct Target { unsigned texture = 0, buffer = 0; int width = 0, height = 0; };
  struct UniformSlot { unsigned program = 0; const char* name = nullptr; int location = -1; };
  static constexpr int UniformTableSize = 512;
  bool CheckHeader(const std::string& path, unsigned expect[3], size_t bytes);
  bool Load(const std::string& path, unsigned expect[3], std::vector<unsigned char>& data, size_t bytes);
  unsigned Program(const char* vertex, const char* fragment);
  bool EnsureProgram(unsigned& program, const char* vertex, const char* fragment);
  int At(unsigned program, const char* name);
  void Text(std::vector<float>& quads, const std::string& text, int set, float x, float top, float boxHeight, float tracking, int align);
  unsigned Texture2D(int internal, int width, int height, unsigned format, unsigned type, const void* data, bool mips, bool repeat);
  unsigned Volume3D(int internal, int w, int h, int d, unsigned format, const void* data, bool repeat, bool linear);
  enum class TargetFormat { Rgba16f, R11f, R16f, Rgba8 };
  bool Float(Target& target, int width, int height, bool mips, TargetFormat format = TargetFormat::Rgba16f);
  void DropTarget(Target& target);
  void Blur(float stepX, float stepY, float sigma, float level);
  void DrawClock(const Frame& frame, const Settings& settings, const ClockText& clock, bool blackSeam = false);
  void UpdateClusterLight(const ClusterView& cluster);
  void UpdateStarTiles(const Vec3& eye, bool deep, bool central);
  void Lens(const HoleView& hole, float pxRad);
  void Quad();
  bool EnsurePlanetAssets(Surface surface);
  Surface m_surface = Surface::Saturn;
  void DropPlanetAssets();
  bool EnsureNebulaAssets();
  void DropNebulaAssets();
  bool EnsureClusterAssets();
  void DropClusterAssets();
  bool EnsureGalaxyAssets();
  void DropGalaxyAssets();
  bool EnsureCloudNoise();
  void DropCloudNoise();
  bool m_ready = false;
  std::string m_error, m_dataFolder, m_cacheDir, m_glSignature;
  bool m_hasBinaryCache = false;
  unsigned m_sky = 0, m_skyMesh = 0, m_skyPlain = 0, m_field = 0, m_fieldPlain = 0, m_points = 0, m_diskBand = 0, m_diskMesh = 0, m_diskMeshK1 = 0, m_disk = 0, m_beam = 0, m_globe = 0, m_nebula = 0, m_dust = 0, m_copy = 0, m_down4 = 0, m_sun = 0, m_blur = 0, m_glowSum = 0, m_tone = 0, m_pack = 0;
  unsigned m_glyph = 0, m_galaxy = 0, m_galaxyReproj = 0;
  std::array<UniformSlot, UniformTableSize> m_uniforms{};
  int m_screen = 0;
  Target m_scene, m_toned, m_cloud[2], m_gal[2], m_glow[4][2], m_down8, m_meter, m_meter8, m_packed;
  struct GalPose { Vec3 eye{}, right{}, up{}, forward{}, gx{}, gy{}, gz{}; float tanX = 0, tanY = 0; };
  GalPose m_galPose[2]{};
  int m_galFront = 0, m_galStrip = 0, m_galStrips = 44;
  bool m_galReady = false, m_galPrevValid = false;
  Vec3 m_galPrevEye{}, m_galPrevFwd{}, m_galPrevUp{};
  unsigned m_sceneStencil = 0;
  bool m_hasStencil = false, m_depthStencil = false;
  unsigned m_quadBuffer = 0, m_dynQuadBuffer = 0, m_skyMeshVbo = 0, m_skyMeshIbo = 0, m_diskMeshVbo = 0, m_diskMeshIbo = 0, m_diskBandVbo = 0, m_diskBandIbo = 0, m_galMeshVbo = 0, m_galMeshIbo = 0, m_starBuffer = 0, m_bodyBuffer = 0, m_textBuffer = 0, m_farBuffer = 0, m_reads[2] = {};
  int m_skyMeshIndices = 0, m_diskMeshIndices = 0, m_diskBandIndices = 0, m_galMeshIndices = 0;
  std::string m_clockKey;
  int m_clockCounts[3] = {};
  int m_clockStarts[3] = {};
  static constexpr int StarGrid = 5, StarTileCount = 1 + 6 * StarGrid * StarGrid; // Tile 0: cluster + < 20 pc; Tiles 1..150: 6x5x5 angular sky grid
  struct StarTile { int start = 0, count = 0; Vec3 dir{}; float halfAngle = 0, minDist = 12.0f, peakLight = 0; };
  struct RawStar { float x, y, z, peak10; unsigned short r, g, b, pad; };
  std::array<StarTile, StarTileCount> m_starTiles{};
  std::vector<RawStar> m_starRaw, m_coreRaw;
  std::vector<unsigned char> m_starQuiet;
  std::vector<float> m_starApparent;
  int m_supergiantRow = 0;
  Vec3 m_starCacheEye{};
  bool m_starCacheValid = false, m_starCacheDeep = true, m_starCacheCentral = false;
  unsigned m_bulge = 0;
  unsigned m_cube = 0, m_noise = 0, m_atlas = 0, m_bend = 0, m_images = 0, m_geo = 0, m_phase = 0, m_bounds = 0, m_planetMap = 0, m_ringMap = 0, m_moonMap = 0;
  unsigned m_clouds = 0, m_nebulaInd = 0, m_nebulaBricks = 0, m_clusterInd = 0, m_clusterBricks = 0, m_clusterLight = 0;
  std::array<Lamp, ClusterLamps> m_lightLamps{};
  int m_lightLampCount = 0;
  float m_lightMax = 1.0f;
  std::array<float, 256> m_geoEtaMin{}, m_geoEtaMax{};
  unsigned m_map = 0;
  CameraState m_camera{};
  double m_tableRadius = 0, m_tableSpeed = 0, m_phaseRadius = 0, m_phaseSpeed = 0;
  float m_shadow = 0, m_first = 0, m_widest = 0, m_phaseFirst = 1e-7f, m_boundsPxRad = 0;
  bool m_hasWideK1 = false;
  float m_widestK[3] = {3.14159265f, 3.14159265f, 3.14159265f};
  float m_maxPrimaryShift = 0, m_maxSecondaryAngle = 0;
  std::vector<float> m_priShift, m_priGain, m_secAngle, m_secGain;
  float m_exposure = 1, m_mean = 0;
  unsigned m_frames = 0;
};
}
