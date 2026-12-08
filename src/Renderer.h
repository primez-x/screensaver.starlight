#pragma once
#include "Scene.h"
#include <map>
#include <string>
#include <vector>
namespace starlight
{
// The clock and date as text. An empty `hours` hides the clock.
struct ClockText { std::string hours, minutes, day; int month = 0; };
// Draws one Frame with OpenGL ES 3. Call every method on the thread that owns Kodi's GL context.
class Renderer
{
public:
  ~Renderer() { Release(); }
  // Loads the baked data and builds every GL object. False leaves nothing allocated.
  bool Init(const std::string& dataFolder);
  void Draw(const Frame& frame, const Settings& settings, const ClockText& clock, int x, int y, int width, int height);
  void Release();
  // The framebuffer that receives the finished frame. Init() records the bound one.
  void Screen(int framebuffer) { m_screen = framebuffer; }
  const std::string& Error() const { return m_error; }
private:
  bool Load(const std::string& path, unsigned expect[3], std::vector<unsigned char>& data, size_t bytes);
  unsigned Program(const char* vertex, const char* fragment);
  int At(unsigned program, const char* name);
  void Text(std::vector<float>& quads, const std::string& text, int set, float x, float top, float boxHeight, float tracking, int align);
  unsigned Texture2D(int internal, int width, int height, unsigned format, unsigned type, const void* data, bool mips, bool repeat);
  bool m_ready = false;
  std::string m_error;
  unsigned m_sky = 0, m_star = 0, m_disk = 0, m_jet = 0, m_glyph = 0, m_present = 0;
  std::map<std::pair<unsigned, std::string>, int> m_uniforms;
  int m_screen = 0;
  unsigned m_target = 0, m_targetTexture = 0;
  int m_targetWidth = 0, m_targetHeight = 0;
  unsigned m_meshBuffer = 0, m_meshIndex = 0, m_starBuffer = 0, m_quadBuffer = 0, m_bodyBuffer = 0, m_textBuffer = 0;
  unsigned m_cube = 0, m_lens = 0, m_order0 = 0, m_order1 = 0, m_extra = 0, m_noise = 0, m_atlas = 0;
  int m_meshCount = 0;
  // Stars sorted into sky cells, so each frame draws only the cells near the view or the hole.
  struct Cell { Vec3 centre; float radius; int first, count, bright; };
  std::vector<Cell> m_cells;
};
}
