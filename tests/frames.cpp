// Draws frames on the host with the renderer of the add-on, for a comparison with the look-development frames.
//
//   starlight_frames <data folder> spec <frame file> <output prefix> [frames]
//       draws the frame of a frame file, `frames` times in a row (4 without a value).
//   starlight_frames <data folder> scene <seed> <hour> <width> <height> <output prefix> [frames] [step] [style] [ambient]
//       draws the scene of a launch with `seed` at the time `hour` (seconds on the hour) and writes that frame as
//       <prefix>.spec. With `frames` above 1 the program draws that many frames, `step` seconds apart, ends at
//       `hour`, and keeps the last frame. style 0 is Deep space, 1 is Quiet sky; ambient 0 turns the ambient effects off.
//   starlight_frames <data folder> clip <seed> <hour> <seconds> <rate> <width> <height> <output file> [speed] [style] [ambient]
//       draws `seconds` of picture from the time `hour` on, `rate` frames per second, into one file of raw RGB
//       frames (top row first) for a video encoder. `speed` above 1 runs the hour faster than the picture.
//       The exposure runs from frame to frame, as in the add-on.
//
// Output: <prefix>.rgb (8-bit display image, top row first), <prefix>.light (32-bit float RGB scene light, top row
// first) and <prefix>.txt (size, start time of the launch, exposure and light meter value of each frame). A clip
// writes <output file>.txt.
//
// A frame file holds one record per line, a key and numbers:
//   size W H / camera right(3) up(3) forward(3) / eye x y z / gains sky stars fade / exposure E (pinned)
//   deep 0|1 / accent r g b / accent2 r g b / hole direction(3) x(3) y(3) normal(3) radius speed
//   flow turns offset weight contrast (twice) / spot azimuth radius gain size stretch (up to 4 lines)
//   level activity jet jetFront disk / point direction(3) lens light(3) soft / clock hours minutes day month
//   nucleus eye(3) share / approach share / pulse bass treble recoil / surface map colour(3) / star direction(3) light
//   globe centre(3) axis(3) prime(3) scale polar ringInner ringOuter haze tint(3) moon disc
//   nebula eye(3) x(3) y(3) z(3) share / sun centre(3) drift disc
//   cluster eye(3) share / lamp place(3) power (up to 8 lines) / galaxy eye(3) x(3) y(3) z(3) gain far
//   lift ring(64): the music light of the galaxy rings
#include "Journey.h"
#include "Renderer.h"
#include <algorithm>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
using namespace starlight;
namespace
{
struct Job
{
  Frame frame{};
  Settings settings;
  ClockText clock;
  int width = 1920, height = 1080;
};

void Require(bool condition, const std::string& message)
{
  if (!condition) throw std::runtime_error(message);
}

Job ReadSpec(const std::string& path)
{
  Job job;
  std::ifstream file(path);
  Require(file.good(), "cannot read " + path);
  Frame& frame = job.frame;
  HoleView& hole = frame.hole;
  const auto vec = [](std::istream& in) { Vec3 v; in >> v.x >> v.y >> v.z; return v; };
  for (std::string line; std::getline(file, line);)
  {
    std::istringstream in(line);
    std::string key;
    in >> key;
    if (key == "size") in >> job.width >> job.height;
    else if (key == "camera") frame.right = vec(in), frame.up = vec(in), frame.forward = vec(in);
    else if (key == "eye") frame.eye = vec(in);
    else if (key == "gains") in >> frame.sky >> frame.stars >> frame.fade;
    else if (key == "nucleus") frame.nuclearEye = vec(in), in >> frame.nucleus;
    else if (key == "approach") in >> frame.approach;
    else if (key == "pulse") frame.pulse = vec(in);
    else if (key == "exposure") in >> frame.limit, frame.fixedExposure = true;
    else if (key == "deep") in >> job.settings.deep;
    else if (key == "accent") in >> job.settings.accent[0] >> job.settings.accent[1] >> job.settings.accent[2];
    else if (key == "accent2") in >> job.settings.accent2[0] >> job.settings.accent2[1] >> job.settings.accent2[2];
    else if (key == "hole") hole.direction = vec(in), hole.x = vec(in), hole.y = vec(in), hole.normal = vec(in), in >> hole.radius >> hole.speed;
    else if (key == "flow")
      for (Flow& flow : hole.flow) in >> flow.turns >> flow.offset >> flow.weight >> flow.contrast;
    else if (key == "spot" && hole.spotCount < 4)
    {
      Spot& spot = hole.spots[hole.spotCount++];
      in >> spot.azimuth >> spot.radius >> spot.gain >> spot.size >> spot.stretch;
    }
    else if (key == "level")
    {
      in >> hole.activity >> hole.jet >> hole.jetFront;
      if (!(in >> hole.disk)) in.clear(), hole.disk = 1;      // a file without the disk share holds the full disk
    }
    else if (key == "point" && frame.pointCount < MaxBodies)
    {
      Point& point = frame.points[frame.pointCount++];
      point.direction = vec(in);
      in >> point.lens;
      point.light = vec(in);
      in >> point.soft;
    }
    else if (key == "clock") in >> job.clock.hours >> job.clock.minutes >> job.clock.day >> job.clock.month;
    else if (key == "surface")
    {
      int index = 0;
      in >> index >> frame.planet.colour[0] >> frame.planet.colour[1] >> frame.planet.colour[2];
      Require(index >= 0 && index <= static_cast<int>(Surface::Proxima), "unknown surface in " + path);
      frame.planet.surface = static_cast<Surface>(index);
    }
    else if (key == "star") frame.planet.star = vec(in), in >> frame.planet.starLight;
    else if (key == "sun") frame.star.centre = vec(in), in >> frame.star.drift >> frame.star.disc;
    else if (key == "galaxy")
    {
      GalaxyView& view = frame.galaxy;
      view.eye = vec(in), view.x = vec(in), view.y = vec(in), view.z = vec(in), in >> view.gain >> view.far;
    }
    else if (key == "lift")
      for (float& ring : frame.galaxy.lift) in >> ring;
    else if (key == "cluster") frame.cluster.eye = vec(in), in >> frame.cluster.share;
    else if (key == "lamp" && frame.cluster.lamps < ClusterLamps)
    {
      Lamp& lamp = frame.cluster.lamp[frame.cluster.lamps++];
      lamp.place = vec(in), in >> lamp.power;
    }
    else if (key == "nebula") frame.nebula.eye = vec(in), frame.nebula.x = vec(in), frame.nebula.y = vec(in), frame.nebula.z = vec(in), in >> frame.nebula.share;
    else if (key == "globe" && frame.planet.count < MaxGlobes)
    {
      Globe& globe = frame.planet.globes[frame.planet.count++];
      globe.centre = vec(in), globe.axis = vec(in), globe.prime = vec(in);
      in >> globe.scale >> globe.polar >> globe.ringInner >> globe.ringOuter >> globe.haze >> globe.tint[0] >> globe.tint[1] >> globe.tint[2] >> globe.moon >> globe.disc;
    }
    Require(!in.fail(), "bad line in " + path + ": " + line);
  }
  return job;
}

void WriteSpec(const std::string& path, const Job& job, float exposure)
{
  std::ofstream out(path);
  out.precision(9);
  const Frame& frame = job.frame;
  const HoleView& hole = frame.hole;
  const auto vec = [&out](const Vec3& v) { out << ' ' << v.x << ' ' << v.y << ' ' << v.z; };
  out << "size " << job.width << ' ' << job.height << "\ncamera";
  vec(frame.right), vec(frame.up), vec(frame.forward);
  out << "\neye";
  vec(frame.eye);
  if (frame.nucleus > 0)
  {
    out << "\nnucleus";
    vec(frame.nuclearEye);
    out << ' ' << frame.nucleus;
  }
  if (frame.approach > 0) out << "\napproach " << frame.approach;
  if (Length(frame.pulse) > 0) out << "\npulse", vec(frame.pulse);
  out << "\ngains " << frame.sky << ' ' << frame.stars << ' ' << frame.fade << "\nexposure " << exposure << "\ndeep " << job.settings.deep;
  out << "\naccent " << job.settings.accent[0] << ' ' << job.settings.accent[1] << ' ' << job.settings.accent[2];
  out << "\naccent2 " << job.settings.accent2[0] << ' ' << job.settings.accent2[1] << ' ' << job.settings.accent2[2] << '\n';
  if (frame.planet.count > 0)
  {
    out << "surface " << static_cast<int>(frame.planet.surface);
    for (float value : frame.planet.colour) out << ' ' << value;
    out << "\nstar";
    vec(frame.planet.star);
    out << ' ' << frame.planet.starLight << '\n';
    for (int i = 0; i < frame.planet.count; ++i)
    {
      const Globe& globe = frame.planet.globes[i];
      out << "globe";
      vec(globe.centre), vec(globe.axis), vec(globe.prime);
      out << ' ' << globe.scale << ' ' << globe.polar << ' ' << globe.ringInner << ' ' << globe.ringOuter << ' ' << globe.haze << ' ' << globe.tint[0] << ' '
          << globe.tint[1] << ' ' << globe.tint[2] << ' ' << globe.moon << ' ' << globe.disc << '\n';
    }
  }
  if (frame.nebula.share > 0)
  {
    out << "nebula";
    vec(frame.nebula.eye), vec(frame.nebula.x), vec(frame.nebula.y), vec(frame.nebula.z);
    out << ' ' << frame.nebula.share << '\n';
  }
  if (frame.galaxy.gain > 0 || frame.galaxy.far > 0)
  {
    out << "galaxy";
    vec(frame.galaxy.eye), vec(frame.galaxy.x), vec(frame.galaxy.y), vec(frame.galaxy.z);
    out << ' ' << frame.galaxy.gain << ' ' << frame.galaxy.far << '\n';
    if (std::any_of(frame.galaxy.lift.begin(), frame.galaxy.lift.end(), [](float ring) { return ring > 0; }))
    {
      out << "lift";
      for (float ring : frame.galaxy.lift) out << ' ' << ring;
      out << '\n';
    }
  }
  if (frame.cluster.share > 0)
  {
    out << "cluster";
    vec(frame.cluster.eye);
    out << ' ' << frame.cluster.share << '\n';
    for (int k = 0; k < frame.cluster.lamps; ++k)
    {
      out << "lamp";
      vec(frame.cluster.lamp[k].place);
      out << ' ' << frame.cluster.lamp[k].power << '\n';
    }
  }
  if (frame.star.disc > 0)
  {
    out << "sun";
    vec(frame.star.centre);
    out << ' ' << frame.star.drift << ' ' << frame.star.disc << '\n';
  }
  // Free lights show without a hole too.
  if (hole.radius <= 0)
    for (int i = 0; i < frame.pointCount; ++i)
    {
      out << "point";
      vec(frame.points[i].direction);
      out << ' ' << frame.points[i].lens;
      vec(frame.points[i].light);
      out << ' ' << frame.points[i].soft << '\n';
    }
  if (hole.radius > 0)
  {
    out << "hole";
    vec(hole.direction), vec(hole.x), vec(hole.y), vec(hole.normal);
    out.precision(17);
    out << ' ' << hole.radius << ' ' << hole.speed << "\nflow";
    out.precision(9);
    for (const Flow& flow : hole.flow) out << ' ' << flow.turns << ' ' << flow.offset << ' ' << flow.weight << ' ' << flow.contrast;
    out << '\n';
    for (int i = 0; i < hole.spotCount; ++i)
      out << "spot " << hole.spots[i].azimuth << ' ' << hole.spots[i].radius << ' ' << hole.spots[i].gain << ' ' << hole.spots[i].size << ' ' << hole.spots[i].stretch << '\n';
    out << "level " << hole.activity << ' ' << hole.jet << ' ' << hole.jetFront << ' ' << hole.disk << '\n';
    for (int i = 0; i < frame.pointCount; ++i)
    {
      out << "point";
      vec(frame.points[i].direction);
      out << ' ' << frame.points[i].lens;
      vec(frame.points[i].light);
      out << ' ' << frame.points[i].soft << '\n';
    }
  }
}

// A GLES 3 context without a window.
void Context()
{
  const EGLDisplay display = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
  Require(display != EGL_NO_DISPLAY && eglInitialize(display, nullptr, nullptr), "no EGL display");
  Require(eglBindAPI(EGL_OPENGL_ES_API), "no OpenGL ES");
  const EGLint attributes[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE};
  EGLConfig config = nullptr;
  EGLint count = 0;
  Require(eglChooseConfig(display, attributes, &config, 1, &count) && count == 1, "no EGL config for OpenGL ES 3");
  const EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
  const EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
  Require(context != EGL_NO_CONTEXT && eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context), "no OpenGL ES 3 context");
}

// The pixels of the bound framebuffer, top row first, three values per pixel.
template <typename T> std::vector<T> Pixels(int width, int height, GLenum type)
{
  std::vector<T> raw(static_cast<size_t>(width) * height * 4), out(static_cast<size_t>(width) * height * 3);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, width, height, GL_RGBA, type, raw.data());
  Require(glGetError() == GL_NO_ERROR, "cannot read the frame back");
  for (int row = 0; row < height; ++row)
    for (int column = 0; column < width; ++column)
      for (int channel = 0; channel < 3; ++channel)
        out[(static_cast<size_t>(row) * width + column) * 3 + channel] = raw[(static_cast<size_t>(height - 1 - row) * width + column) * 4 + channel];
  return out;
}
template <typename T> void Save(const std::string& path, const std::vector<T>& values)
{
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(values.data()), values.size() * sizeof(T));
}
}

int main(int argc, char** argv)
{
  try
  {
    Require(argc >= 5, "usage: starlight_frames <data folder> spec <frame file> <prefix> [frames] | scene <seed> <hour> <width> <height> <prefix> "
                       "[frames] [step] [style] [ambient] | clip <seed> <hour> <seconds> <rate> <width> <height> <file> [speed] [style] [ambient]");
    const std::string data = std::string(argv[1]) + "/", mode = argv[2];
    Job job;
    std::string prefix;
    int frames = 4;                     // the light meter value of a frame arrives two frames later
    double hour = 0, step = 1.0 / 60, speed = 1;
    std::unique_ptr<Scene> scene;
    const bool clip = mode == "clip";
    const auto launch = [&](int style, int ambient)
    {
      if (argc > style) job.settings.deep = std::atoi(argv[style]) == 0;
      if (argc > ambient) job.settings.ambient = std::atoi(argv[ambient]) != 0;
      scene = std::make_unique<Scene>(static_cast<std::uint32_t>(std::strtoul(argv[3], nullptr, 10)), job.settings);
    };
    if (mode == "spec")
    {
      job = ReadSpec(argv[3]);
      prefix = argv[4];
      if (argc > 5) frames = std::max(std::atoi(argv[5]), 1);
    }
    else if (clip)
    {
      Require(argc >= 10, "clip needs <seed> <hour> <seconds> <rate> <width> <height> <file>");
      hour = std::atof(argv[4]);
      step = 1 / std::atof(argv[6]);
      frames = std::max(static_cast<int>(std::atof(argv[5]) / step + 0.5), 1);
      job.width = std::atoi(argv[7]), job.height = std::atoi(argv[8]);
      prefix = argv[9];
      if (argc > 10) speed = std::atof(argv[10]);
      launch(11, 12);
    }
    else
    {
      Require(mode == "scene" && argc >= 8, "scene needs <seed> <hour> <width> <height> <prefix>");
      hour = std::atof(argv[4]);
      job.width = std::atoi(argv[5]), job.height = std::atoi(argv[6]);
      prefix = argv[7];
      if (argc > 8) frames = std::max(std::atoi(argv[8]), 1);
      if (argc > 9) step = std::atof(argv[9]);
      launch(10, 11);
    }
    // Seconds after the launch at which the scene reaches the time `hour`.
    const double seconds = scene ? std::fmod(hour - scene->Start() + 2 * HourSeconds, HourSeconds) : 0;
    Require(job.width > 0 && job.height > 0, "bad frame size");
    Context();
    unsigned screen = 0, texture = 0, reader = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, job.width, job.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &screen);
    glBindFramebuffer(GL_FRAMEBUFFER, screen);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    Renderer renderer;
    Require(renderer.Init(data), renderer.Error());
    std::ofstream log(prefix + ".txt");
    log << "renderer " << glGetString(GL_RENDERER) << "\nsize " << job.width << ' ' << job.height << '\n';
    if (scene) log << "start " << scene->Start() << '\n';            // the time of the hour at which this launch begins
    std::ofstream film;
    if (clip) film.open(prefix, std::ios::binary);
    for (int n = 0; n < frames; ++n)
    {
      // A clip runs forward from `hour`; a scene ends at `hour`.
      if (scene) job.frame = scene->At(clip ? seconds + n * step * speed : seconds - (frames - 1 - n) * step);
      glBindFramebuffer(GL_FRAMEBUFFER, screen);
      Require(renderer.Draw(job.frame, job.settings, job.clock, static_cast<float>(step), 0, 0, job.width, job.height), renderer.Error());
      if (!clip || n % 30 == 0) log << "frame " << n << " exposure " << renderer.Exposure() << " meter " << renderer.Mean() << '\n';
      if (clip)
      {
        glBindFramebuffer(GL_FRAMEBUFFER, screen);
        const std::vector<unsigned char> image = Pixels<unsigned char>(job.width, job.height, GL_UNSIGNED_BYTE);
        film.write(reinterpret_cast<const char*>(image.data()), image.size());
      }
    }
    Require(glGetError() == GL_NO_ERROR, "GL error while drawing");
    if (clip) return 0;
    if (scene) WriteSpec(prefix + ".spec", job, renderer.Exposure());
    glBindFramebuffer(GL_FRAMEBUFFER, screen);
    Save(prefix + ".rgb", Pixels<unsigned char>(job.width, job.height, GL_UNSIGNED_BYTE));
    const int lines = std::min(job.height, 1080), across = job.width * lines / job.height;
    glGenFramebuffers(1, &reader);
    glBindFramebuffer(GL_FRAMEBUFFER, reader);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, renderer.SceneTexture(), 0);
    Save(prefix + ".light", Pixels<float>(across, lines, GL_FLOAT));
    log << "light " << across << ' ' << lines << '\n';
    return 0;
  }
  catch (const std::exception& error)
  {
    std::cerr << "starlight_frames: " << error.what() << '\n';
    return 1;
  }
}
