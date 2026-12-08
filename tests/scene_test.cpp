// Host checks for the scene model. Each block names the failure the check guards against.
//
// Burn-in and layout:
//  - a lit element stops moving, or two glides share a rhythm, so the layout repeats;
//  - the hole stays near one place for a large part of a 10 minute session, so the bright inner disk loads the same pixels;
//  - a glide reverses in one frame, so the hole or the clock bounces like a ball off a wall;
//  - every launch starts at the same place;
//  - the disk leaves the screen, or meets the clock;
//  - the camera axes or the hole plane stop being orthonormal, so the picture shears.
// Disk flow:
//  - the two flow phases do not sum to one, or wind without bound, so the disk flashes or smears.
// The 60 minute story:
//  - the story does not loop, or a body jumps between frames;
//  - an orbiting star breaks Kepler's third law against the disk, or dives into the disk early;
//  - captured matter does not end in the disk or at the inner edge, or shines from inside the horizon;
//  - jets fire outside the short burst that follows the disrupted star;
//  - Ambient off or Quiet sky still shows story elements that the setting removes;
//  - a body is brighter than the cap, or the body list overflows.
#include "Baked.h"
#include "Scene.h"
#include <algorithm>
#include <cmath>
#include <iostream>
using namespace starlight;
namespace
{
int failures = 0;
void Check(bool condition, const char* message)
{
  if (!condition)
  {
    std::cerr << "FAIL: " << message << '\n';
    ++failures;
  }
}
float Length(const Vec3& v) { return std::sqrt(Dot(v, v)); }
bool Near(float a, float b, float tolerance = 1e-3f) { return std::fabs(a - b) <= tolerance; }
}

int main()
{
  const Settings deep;
  // Glide periods: all different, and no pair in a simple ratio.
  const float periods[] = {HoleX.seconds, HoleY.seconds, ClockX.seconds, ClockY.seconds};
  for (int a = 0; a < 4; ++a)
    for (int b = a + 1; b < 4; ++b)
      for (int n = 1; n <= 4; ++n)
        for (int m = 1; m <= 4; ++m)
          Check(std::fabs(periods[a] * n - periods[b] * m) > 1, "two glides share a rhythm");

  // Dwell: split the hole travel area into 6 x 6 cells. In a 10 minute session no cell may hold the hole
  // centre for more than 11% of the time (66 s); an even spread gives 2.8%.
  for (std::uint32_t seed = 1; seed <= 24; ++seed)
  {
    const Scene scene(seed, deep);
    int cells[36] = {};
    const int samples = 1200;
    for (int n = 0; n < samples; ++n)
    {
      const Frame frame = scene.At(n * 0.5);
      const int column = std::clamp(static_cast<int>((frame.holeX - HoleX.centre + HoleX.travel) / (2 * HoleX.travel) * 6), 0, 5);
      const int row = std::clamp(static_cast<int>((frame.holeY - HoleY.centre + HoleY.travel) / (2 * HoleY.travel) * 6), 0, 5);
      ++cells[row * 6 + column];
    }
    Check(*std::max_element(cells, cells + 36) <= samples * 0.11, "the hole dwells near one place in a 10 minute session");
  }
  // Turns: a glide changes speed by at most 2% of the top speed from one frame to the next.
  {
    const Scene scene(5, deep);
    const double frameSeconds = 1.0 / 60;
    float worstX = 0, worstY = 0, worstClockX = 0, worstClockY = 0;
    Frame a = scene.At(0), b = scene.At(frameSeconds);
    for (int n = 2; n < 60 * 1200; ++n)
    {
      const Frame c = scene.At(n * frameSeconds);
      worstX = std::max(worstX, std::fabs(c.holeX - 2 * b.holeX + a.holeX));
      worstY = std::max(worstY, std::fabs(c.holeY - 2 * b.holeY + a.holeY));
      worstClockX = std::max(worstClockX, std::fabs(c.clockX - 2 * b.clockX + a.clockX));
      worstClockY = std::max(worstClockY, std::fabs(c.clockY - 2 * b.clockY + a.clockY));
      a = b;
      b = c;
    }
    const auto step = [&](const Glide& glide) { return 2 * glide.travel / glide.seconds * static_cast<float>(frameSeconds); };
    Check(worstX <= 0.02f * step(HoleX) && worstY <= 0.02f * step(HoleY)
          && worstClockX <= 0.02f * step(ClockX) && worstClockY <= 0.02f * step(ClockY), "a glide reverses in one frame");
  }

  const float pixelsPerMass = baked::Focal / baked::Distance;
  const float diskHalfWidth = baked::DiskOuter * pixelsPerMass * std::cos(DiskRoll);
  const float diskHalfHeight = baked::DiskOuter * pixelsPerMass * (std::sin(DiskRoll) + std::sin(baked::Elevation));
  for (std::uint32_t seed : {1u, 2u, 3u, 77u})
  {
    const Scene scene(seed, deep);
    Frame before = scene.At(0);
    for (int second = 1; second <= 6 * 3600; second += 7)
    {
      const Frame frame = scene.At(second);
      Check(frame.holeX - diskHalfWidth >= 0 && frame.holeX + diskHalfWidth <= ScreenWidth
            && frame.holeY - diskHalfHeight >= 0 && frame.holeY + diskHalfHeight <= ScreenHeight, "the disk leaves the screen");
      // Clock ink: hours and minutes span x 0..292 and the date row ends at y 156 from the clock origin.
      Check(frame.clockX + 292 < frame.holeX - diskHalfWidth, "the clock meets the disk");
      Check(frame.clockX - 60 >= 0 && frame.clockY >= 0 && frame.clockY + 156 <= ScreenHeight, "the clock leaves the screen");
      Check(Near(Length(frame.forward), 1) && Near(Length(frame.up), 1) && Near(Length(frame.right), 1)
            && Near(Dot(frame.forward, frame.up), 0) && Near(Dot(frame.forward, frame.right), 0), "the camera axes are not orthonormal");
      Check(Near(Length(frame.hole), 1) && Near(Dot(frame.hole, frame.holeRight), 0) && Near(Dot(frame.hole, frame.holeUp), 0)
            && Near(Dot(frame.holeRight, frame.holeUp), 0), "the hole plane is not orthonormal");
      Check(Near(frame.flow[0].weight + frame.flow[1].weight, 1) && std::fabs(frame.flow[0].turns) < 14 && std::fabs(frame.flow[1].turns) < 14
            && frame.flow[0].contrast >= 1 && frame.flow[0].contrast < 1.5f, "the disk flow phases are out of range");
      if (second % 63 == 1)
      {
        const Frame later = scene.At(second + 60.0);
        Check(std::fabs(later.holeX - frame.holeX) + std::fabs(later.holeY - frame.holeY) > 8, "the hole stopped moving");
        Check(std::fabs(later.clockX - frame.clockX) + std::fabs(later.clockY - frame.clockY) > 4, "the clock stopped moving");
        Check(std::acos(std::min(1.0f, Dot(later.forward, frame.forward))) > 0.01f, "the sky stopped moving");
      }
      before = frame;
    }
  }
  const Frame one = Scene(1, deep).At(0), two = Scene(2, deep).At(0);
  Check(std::fabs(one.holeX - two.holeX) + std::fabs(one.holeY - two.holeY) > 1 && Dot(one.forward, two.forward) < 0.9999f,
        "two launches start at the same place");

  // ---- the story
  const float kepler = 2 * 3.14159265f / DiskRate;    // seconds = kepler * a^1.5
  for (int star = 0; star < StarCount; ++star)
  {
    Check(Near(Stars[star].period / (kepler * std::pow(Stars[star].axis, 1.5f)), 1, 0.01f), "a star orbit breaks Kepler's third law");
    Check(Near(static_cast<float>(std::remainder(CycleSeconds, Stars[star].period)), 0, 0.01f), "a star orbit does not close over the cycle");
    Check(Stars[star].axis * (1 - Stars[star].eccentricity) > baked::DiskOuter * 0.5f, "a star orbit dives deep into the disk");
  }
  Story previous = StoryAt(0, deep);
  float jetSeconds = 0;
  bool jetOutside = false, streamEndsInside = false;
  const double step = 1.0 / 30;
  for (double t = step; t <= CycleSeconds + 1; t += step)
  {
    const Story story = StoryAt(t, deep);
    Check(story.count <= MaxBodies && story.spotCount <= 4, "the body list overflows");
    Check(story.activity >= 0.9f && story.activity <= 2.2f, "the disk activity is out of range");
    for (int i = 0; i < story.count; ++i)
    {
      const Body& body = story.bodies[i];
      const float peak = std::max({body.light.x, body.light.y, body.light.z});
      const float radius = Length(body.position);
      Check(std::isfinite(radius) && std::isfinite(peak) && peak >= 0 && peak <= BodyCap, "a body light is out of range");
      Check(peak == 0 || radius > 2.6f, "a body shines from inside the horizon");
    }
    // The first slots are the orbiting stars and the planet: they never jump.
    for (int i = 0; i < FixedBodies; ++i)
    {
      const float moved = Length(story.bodies[i].position - previous.bodies[i].position);
      const bool lit = std::max(story.bodies[i].light.x, previous.bodies[i].light.x) > 0;
      Check(!lit || moved < 6, "an orbiting body jumps between frames");
    }
    for (int i = 0; i < story.spotCount; ++i)
      Check(story.spots[i].radius > baked::DiskInner && story.spots[i].radius < baked::DiskOuter && story.spots[i].gain >= 0
            && story.spots[i].gain < 9, "a hot spot is outside the disk");
    if (story.jet > 0.01f)
    {
      jetSeconds += static_cast<float>(step);
      jetOutside |= t < DisruptionStart || t > DisruptionStart + 400;
    }
    if (t > DisruptionStart + DisruptionSeconds - 1 && t < DisruptionStart + DisruptionSeconds)
      for (int i = FixedBodies; i < story.count; ++i)
        streamEndsInside |= Length(story.bodies[i].position) < baked::DiskInner + 3;
    previous = story;
  }
  Check(jetSeconds > 20 && jetSeconds < 200, "the jet burst is not a short rare event");
  Check(!jetOutside, "jets fire outside the burst after the disrupted star");
  Check(streamEndsInside, "the disrupted star does not end at the inner edge of the disk");
  const Story start = StoryAt(0.5, deep), loop = StoryAt(CycleSeconds + 0.5, deep);
  Check(start.count == loop.count && Near(start.activity, loop.activity) && Near(start.jet, loop.jet), "the story does not loop");
  for (int i = 0; i < std::min(start.count, loop.count); ++i)
    Check(Length(start.bodies[i].position - loop.bodies[i].position) < 0.05f, "a body does not return after one cycle");
  // No pop at the wrap: the last frame of a cycle and the first frame of the next are neighbours.
  const Story last = StoryAt(CycleSeconds - 0.01, deep), first = StoryAt(0.01, deep);
  Check(last.spotCount == first.spotCount && last.count == first.count, "the story changes the cast at the wrap");
  for (int i = 0; i < std::min(last.spotCount, first.spotCount); ++i)
  {
    const float turn = std::fabs(last.spots[i].azimuth - first.spots[i].azimuth);
    Check(std::min(turn, 1 - turn) < 0.002f && Near(last.spots[i].radius, first.spots[i].radius) && Near(last.spots[i].gain, first.spots[i].gain, 0.01f),
          "a hot spot jumps when the story wraps");
  }
  for (int i = 0; i < std::min(last.count, first.count); ++i)
    Check(Length(last.bodies[i].position - first.bodies[i].position) < 0.5f, "a body jumps when the story wraps");
  // Each hot spot orbits with the gas: Kepler's law with the disk rate.
  const Story early = StoryAt(100, deep), later = StoryAt(101, deep);
  float moved = early.spots[0].azimuth - later.spots[0].azimuth;
  moved -= std::floor(moved);
  Check(Near(moved * 2 * 3.14159265f, DiskRate * std::pow(early.spots[0].radius, -1.5f), 0.004f), "the steady hot spot does not orbit with the gas");
  // Every captured small body ends inside the disk.
  for (int event = 0; event < 40; ++event)
  {
    const Capture capture = CaptureAt(event);
    Check(capture.endRadius > baked::DiskInner + 2 && capture.endRadius < baked::DiskOuter - 4, "a captured body does not end in the disk");
  }
  Settings still = deep;
  still.ambient = false;
  Settings quiet = deep;
  quiet.deep = false;
  for (double t = 0; t < CycleSeconds; t += 3.7)
  {
    const Story off = StoryAt(t, still), calm = StoryAt(t, quiet);
    Check(off.count == 0 && off.spotCount == 0 && off.jet == 0 && Near(off.activity, 1), "Ambient off still shows story elements");
    Check(calm.jet == 0 && calm.activity < 1.2f, "Quiet sky still shows the large events");
    for (int i = 0; i < FixedBodies && i < calm.count; ++i)
      Check(std::max({calm.bodies[i].light.x, calm.bodies[i].light.y, calm.bodies[i].light.z}) == 0, "Quiet sky still shows the orbiting stars");
  }
  // Points for the renderer: unit directions, and a lens only for bodies behind the hole.
  const Scene scene(5, deep);
  for (double t = 0; t < CycleSeconds; t += 11.3)
  {
    const Frame frame = scene.At(t);
    for (int i = 0; i < frame.pointCount; ++i)
      Check(Near(Length(frame.points[i].direction), 1) && frame.points[i].lens >= 0 && frame.points[i].lens < 0.03f, "a body point is malformed");
  }
  if (failures) return 1;
  std::cout << "PASS: scene model\n";
  return 0;
}
