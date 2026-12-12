#include "Renderer.h"
#include <kodi/addon-instance/Screensaver.h>
#include <kodi/gui/General.h>
#include <kodi/gui/Window.h>
#include <GLES3/gl3.h>
#include <kodi/General.h>
#include <chrono>
#include <ctime>
#include <exception>
#include <fstream>
#include <memory>
#include <random>
namespace
{
using Clock = std::chrono::steady_clock;
// "RRGGBB" to linear light; anything else keeps the fallback.
std::array<float, 3> Colour(const std::string& hex, std::array<float, 3> fallback)
{
  if (hex.size() != 6 || hex.find_first_not_of("0123456789ABCDEFabcdef") != std::string::npos) return fallback;
  std::array<float, 3> colour{};
  for (int n = 0; n < 3; ++n)
    colour[n] = std::pow(std::stoi(hex.substr(n * 2, 2), nullptr, 16) / 255.0f, 2.2f);
  return colour;
}

// Kodi renders the visualisation control under the idle dialog on the same GUI thread.
// The active journey consumes the pulse once. Only a standalone music window needs a second scene.
bool journeyActive = false;
const starlight::MusicResponse* journeyMusic = nullptr;

struct Orbit
{
  Orbit(const char* folder, const char* cache, std::uint32_t seed) : data(folder), scene(seed, settings)
  {
    settings.clock = false;
    renderer.SetCacheDir(cache);
  }
  ~Orbit()
  {
    if (journeyMusic == &music) journeyMusic = nullptr;
  }
  const char* Draw(const StarlightAudio& audio, const float* colours, float step, bool reset)
  {
    if (reset) music = {};
    music.Advance(audio, step);
    if (journeyActive)
    {
      journeyMusic = &music;
      return nullptr;
    }
    // Skin animations can move the control or change the render target between frames.
    GLint viewport[4], target;
    glGetIntegerv(GL_VIEWPORT, viewport);
    if (viewport[2] <= 0 || viewport[3] <= 0) return nullptr;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &target);
    if (!ready)
    {
      if (!renderer.Init(data, true)) return renderer.Error().c_str();
      ready = true;
    }
    renderer.Screen(target);
    for (int k = 0; k < 3; ++k)
    {
      settings.accent[k] = std::pow(colours[k], 2.2f);
      settings.accent2[k] = std::pow(colours[k + 4], 2.2f);
    }
    time += step;
    auto frame = scene.Orbit(time);
    music.Apply(frame);
    if (!renderer.Draw(frame, settings, {}, step, viewport[0], viewport[1], viewport[2], viewport[3]))
      return renderer.Error().c_str();
    return nullptr;
  }
  std::string data, error;
  starlight::Settings settings;
  starlight::Scene scene;
  starlight::MusicResponse music;
  starlight::Renderer renderer;
  double time = 0;
  bool ready = false;
};
}

extern "C" const StarlightMusic* StarlightMusicV1()
{
  static const StarlightMusic api{
    [](const char* data, const char* cache, std::uint32_t seed) -> void*
    {
      try { return new Orbit(data, cache, seed); }
      catch (const std::exception&) { return nullptr; }
    },
    [](void* handle, const StarlightAudio* audio, const float* colours, float step, bool reset) -> const char*
    {
      auto& orbit = *static_cast<Orbit*>(handle);
      try { return orbit.Draw(*audio, colours, step, reset); }
      catch (const std::exception& error)
      {
        orbit.error = error.what();
        return orbit.error.c_str();
      }
    },
    [](void* handle) { delete static_cast<Orbit*>(handle); }};
  return &api;
}

class ATTR_DLL_LOCAL CStarlight : public kodi::addon::CAddonBase, public kodi::addon::CInstanceScreensaver
{
public:
  bool Start() override
  {
    starlight::Settings settings;
    settings.deep = kodi::addon::GetSettingInt("style", 0) == 0;
    settings.clock = kodi::addon::GetSettingBoolean("show_clock", true);
    settings.ambient = kodi::addon::GetSettingBoolean("ambient_effects", true);
    settings.accent = Colour(kodi::addon::GetSettingString("theme_accent", ""), settings.accent);
    settings.accent2 = Colour(kodi::addon::GetSettingString("theme_accent2", ""), settings.accent);
    m_settings = settings;
    std::uint32_t seed = std::random_device{}();
#ifdef STARLIGHT_DEV
    // Development builds: "/tmp/starlight-dev.txt" holds "<seed> <start seconds> <time scale>".
    // A fourth value above 1 draws into a larger off-screen target, to load a 1080p box like a 4K GUI.
    m_offset = 0, m_scale = 1, m_oversize = 1;
    std::ifstream("/tmp/starlight-dev.txt") >> seed >> m_offset >> m_scale >> m_oversize;
#endif
    m_scene = std::make_unique<starlight::Scene>(seed, settings);
    // The window hosts Kodi's audio control and replaces the previous window until Stop().
    journeyActive = true;
    m_window = std::make_unique<kodi::gui::CWindow>("screensaver-starlight.xml", "Default", false, false);
    m_window->Show();
    m_windowId = kodi::gui::GetCurrentWindowId();
    m_attempted = m_twoPass = m_failed = false;
    m_started = true;
    return true;
  }
  void Stop() override
  {
    m_started = false;
    journeyActive = false;
    journeyMusic = nullptr;
    m_renderer.Release();
    if (m_target)
    {
      glDeleteFramebuffers(1, &m_target);
      glDeleteTextures(1, &m_targetTexture);
      m_target = m_targetTexture = 0;
    }
    if (m_window)
    {
      // Close() returns to the window the user left. When Kodi already moved on (a video started
      // under the screensaver), a Close() would pull the GUI back, so the window is only destroyed.
      if (kodi::gui::GetCurrentWindowId() == m_windowId) m_window->Close();
      m_window.reset();
    }
    m_scene.reset();
  }
  void Render() override
  {
    if (!m_started || m_failed) return;
    // With front-to-back GUI rendering Kodi calls Render() twice per frame. The first call is the
    // opaque pass and writes depth; this scene blends, so only the second call draws.
    GLboolean opaquePass = GL_FALSE;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &opaquePass);
    if (opaquePass)
    {
      m_twoPass = true;
      return;
    }
    if (!m_attempted)
    {
      m_attempted = true;
      glGetIntegerv(GL_VIEWPORT, m_viewport);
      // Region time format: "H" marks a 24 hour clock, a doubled letter a leading zero.
      const std::string format = kodi::GetRegion("time");
      m_day = format.find('H') != std::string::npos;
      m_padded = format.find("HH") != std::string::npos || format.find("hh") != std::string::npos;
      m_renderer.SetCacheDir(kodi::addon::GetUserPath("shader-cache/"));
      if (!m_renderer.Init(kodi::addon::GetAddonPath("resources/data/"))) return Fail(m_renderer.Error());
      m_epoch = m_last = Clock::now();
    }
    const auto now = Clock::now();
    const float step = std::chrono::duration<float>(now - m_last).count();
    m_last = now;
    starlight::ClockText text;
    if (m_settings.clock)
    {
      const std::time_t wall = std::time(nullptr);
      std::tm local{};
      localtime_r(&wall, &local);
      const int hour = m_day ? local.tm_hour : (local.tm_hour + 11) % 12 + 1;
      text.hours = (m_padded && hour < 10 ? "0" : "") + std::to_string(hour);
      text.minutes = (local.tm_min < 10 ? "0" : "") + std::to_string(local.tm_min);
      text.day = std::to_string(local.tm_mday);
      text.month = local.tm_mon + 1;
    }
#ifdef STARLIGHT_DEV
    if (m_oversize > 1)
    {
      GLint screen = 0;
      glGetIntegerv(GL_FRAMEBUFFER_BINDING, &screen);
      const int width = Width() * m_oversize, height = Height() * m_oversize;
      if (!m_target)
      {
        glGenTextures(1, &m_targetTexture);
        glBindTexture(GL_TEXTURE_2D, m_targetTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glBindTexture(GL_TEXTURE_2D, 0);
        glGenFramebuffers(1, &m_target);
        glBindFramebuffer(GL_FRAMEBUFFER, m_target);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_targetTexture, 0);
      }
      m_renderer.Screen(m_target);
      Draw(now, text, step, 0, 0, width, height);
      glBindFramebuffer(GL_READ_FRAMEBUFFER, m_target);
      glBindFramebuffer(GL_DRAW_FRAMEBUFFER, screen);
      glDisable(GL_SCISSOR_TEST);
      glBlitFramebuffer(0, 0, width, height, X(), Y(), X() + Width(), Y() + Height(), GL_COLOR_BUFFER_BIT, GL_LINEAR);
      glBindFramebuffer(GL_FRAMEBUFFER, screen);
    }
    else
#endif
    Draw(now, text, step, X(), Y(), Width(), Height());
    glViewport(m_viewport[0], m_viewport[1], m_viewport[2], m_viewport[3]);
    glEnable(GL_SCISSOR_TEST);
    // Kodi keeps the depth test on in the blended pass when the GUI renders in two passes.
    if (m_twoPass) glEnable(GL_DEPTH_TEST);
#ifdef STARLIGHT_DEV
    const double interval = step * 1000.0;
    m_longest = std::max(m_longest, interval);
    m_late += interval > 25;
    if (++m_frames % 600 == 0)
    {
      kodi::Log(ADDON_LOG_INFO, "Starlight: 600 frames, %d missed (%.2f%%), longest %.1f ms, exposure %.3f, mean light %.2f%%", m_late,
                m_late / 6.0, m_longest, m_renderer.Exposure(), 100 * m_renderer.Mean());
      m_late = 0;
      m_longest = 0;
    }
#endif
  }
private:
  // The scene and the light path code throw for a state that cannot exist. An exception must not leave Render():
  // the picture stays black, and the log names the cause once.
  void Draw(Clock::time_point now, const starlight::ClockText& text, float step, int x, int y, int width, int height)
  {
    try
    {
      const double seconds = m_offset + m_scale * std::chrono::duration<double>(now - m_epoch).count();
      auto frame = m_scene->At(seconds);
      if (journeyMusic && m_settings.ambient) journeyMusic->Apply(frame);
      journeyMusic = nullptr;
      if (!m_renderer.Draw(frame, m_settings, text, step, x, y, width, height)) Fail(m_renderer.Error());
    }
    catch (const std::exception& error)
    {
      Fail(error.what());
    }
  }
  void Fail(const std::string& cause)
  {
    m_failed = true;
    kodi::Log(ADDON_LOG_ERROR, "Starlight: %s", cause.c_str());
  }
  starlight::Renderer m_renderer;
  starlight::Settings m_settings;
  std::unique_ptr<starlight::Scene> m_scene;
  std::unique_ptr<kodi::gui::CWindow> m_window;
  Clock::time_point m_epoch, m_last;
  bool m_started = false, m_attempted = false, m_twoPass = false, m_failed = false, m_day = false, m_padded = false;
  GLint m_viewport[4] = {};
  int m_windowId = 0;
  int m_frames = 0, m_late = 0;
  double m_longest = 0, m_offset = 0, m_scale = 1;
  int m_oversize = 1;
  unsigned m_target = 0, m_targetTexture = 0;
};
ADDONCREATOR(CStarlight)
