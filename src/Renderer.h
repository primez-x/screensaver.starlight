#pragma once
#include "Paths.h"
#include "Scene.h"
#include <map>
#include <string>
#include <vector>
namespace starlight
{
// The clock and date as text. An empty `hours` hides the clock.
struct ClockText { std::string hours, minutes, day; int month = 0; };
// Draws one Frame with OpenGL ES 3. Call every method on the thread that owns Kodi's GL context.
//
// The scene draws as linear light into a 16-bit float target of at most 1080 lines: sky, stars, disk,
// jet, planet, moons, nebula, the close star and point lights. The glow of bright light, the exposure and the display curve follow in one
// pass to the screen. The clock draws last, at screen resolution.
class Renderer
{
public:
  ~Renderer() { Release(); }
  // Loads the baked data and builds every GL object. False leaves nothing allocated.
  bool Init(const std::string& dataFolder);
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
  bool Load(const std::string& path, unsigned expect[3], std::vector<unsigned char>& data, size_t bytes);
  unsigned Program(const char* vertex, const char* fragment);
  int At(unsigned program, const char* name);
  void Text(std::vector<float>& quads, const std::string& text, int set, float x, float top, float boxHeight, float tracking, int align);
  unsigned Texture2D(int internal, int width, int height, unsigned format, unsigned type, const void* data, bool mips, bool repeat);
  bool Float(Target& target, int width, int height, bool mips, bool singleChannel = false);
  void Blur(float stepX, float stepY, float sigma, float level);
  void DrawClock(const Frame& frame, const Settings& settings, const ClockText& clock);
  void Lens(const HoleView& hole);
  void Quad();
  bool m_ready = false;
  std::string m_error;
  unsigned m_sky = 0, m_skyPlain = 0, m_field = 0, m_fieldPlain = 0, m_points = 0, m_disk = 0, m_beam = 0, m_globe = 0, m_nebula = 0, m_dust = 0, m_copy = 0, m_sun = 0, m_blur = 0, m_tone = 0, m_pack = 0;
  unsigned m_glyph = 0, m_galaxy = 0;
  std::map<std::pair<unsigned, std::string>, int> m_uniforms;
  int m_screen = 0;
  Target m_scene, m_cloud[2], m_glow[4][2], m_meter, m_packed;  // m_cloud: a cloud marches at half the size of the scene
  unsigned m_quadBuffer = 0, m_starBuffer = 0, m_bodyBuffer = 0, m_textBuffer = 0, m_farBuffer = 0, m_reads[2] = {};
  unsigned m_cube = 0, m_noise = 0, m_atlas = 0, m_bend = 0, m_images = 0, m_orbit = 0, m_planetMap = 0, m_ringMap = 0, m_moonMap = 0;
  unsigned m_clouds = 0, m_column = 0;       // volumes of the nebula: cloud noise and gas column
  unsigned m_map = 0;                        // top view of the galaxy
  unsigned m_rings = 0;                      // running integrals of the disk light, on the grid of m_orbit
  // The light path tables in m_bend, m_images and m_orbit hold the camera state `m_camera`.
  // `m_tableRadius` and `m_tableSpeed` are the frame values that made that state; 0 before the first hole.
  CameraState m_camera{};
  double m_tableRadius = 0, m_tableSpeed = 0;
  float m_shadow = 0, m_first = 0, m_widest = 0, m_span = 1;
  float m_exposure = 1, m_mean = 0;
  unsigned m_frames = 0;           // frames drawn; the light meter value of a frame arrives two frames later
};
}
