// Host checks for the scene model. Each block names the failure the check guards against.
//
// Burn-in and layout:
//  - a lit element stops moving, or two glides share a rhythm, so the layout repeats;
//  - the hole stays near one place for a large part of a 10 minute session, so the bright inner disk loads the same pixels;
//  - a glide reverses in one frame, so the hole or the clock bounces like a ball off a wall;
//  - every launch starts at the same place;
//  - the hole centre or the clock leaves the screen;
//  - the camera axes or the disk frame stop being orthonormal, or change hand, so the picture shears or mirrors.
// The camera near the hole:
//  - the camera jumps or turns in one frame;
//  - the camera stops going round the hole, so the view of the disk stays the same;
//  - the camera enters the disk, or comes closer than the inner edge without a fall;
//  - a camera that cannot exist: one that hovers at or inside the horizon, or moves at the speed of light.
//    The light path code throws for such a camera, and an exception that leaves Render() ends Kodi;
//  - the frame asks for no exposure target, or for more exposure than the camera has.
// Exposure:
//  - the exposure jumps in one frame, swings round the target with the delay of the light meter, or never reaches the target;
//  - a black frame drives the exposure to infinity or to a NaN;
//  - the exposure leaves the range of the camera or passes the limit of the scene.
// Disk flow:
//  - the two flow phases do not sum to one, or wind without bound, so the disk flashes or smears;
//  - Ambient off still winds the gas.
// The 60 minute story:
//  - the story does not loop, or a body jumps between frames;
//  - an orbiting star breaks Kepler's third law against the disk, or dives into the disk early;
//  - captured matter does not end in the disk or at the inner edge, or shines from inside the horizon;
//  - jets fire outside the short burst that follows the disrupted star;
//  - Ambient off or Quiet sky still shows story elements that the setting removes;
//  - a body is brighter than the cap, or the body list overflows.
// Story bodies as point lights:
//  - a point has no unit direction, a negative lens, or more light than the cap;
//  - a body shows to a camera that falls or that is closer than the body range, where the point lens model fails;
//  - the bodies pop in at the body range instead of a fade;
//  - the disk does not dim a body on the far side of the disk plane.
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
float Peak(const Vec3& light) { return std::max({light.x, light.y, light.z}); }
// Where the hole centre shows on the 1920 x 1080 layout.
struct Pixel { float x, y; };
Pixel HoleOnScreen(const Frame& frame)
{
  const float depth = Dot(frame.hole.direction, frame.forward);
  return {(ScreenWidth - 1) / 2 + baked::Focal * Dot(frame.hole.direction, frame.right) / depth,
          (ScreenHeight - 1) / 2 - baked::Focal * Dot(frame.hole.direction, frame.up) / depth};
}
// Camera place from the hole, in hole masses (sky axes).
Vec3 CameraPlace(const Frame& frame) { return frame.hole.direction * static_cast<float>(-frame.hole.radius); }
float TotalLight(const std::array<Point, MaxBodies>& points, int count)
{
  float total = 0;
  for (int i = 0; i < count; ++i) total += Peak(points[i].light);
  return total;
}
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
      const Pixel hole = HoleOnScreen(scene.At(n * 0.5));
      const int column = std::clamp(static_cast<int>((hole.x - HoleX.centre + HoleX.travel) / (2 * HoleX.travel) * 6), 0, 5);
      const int row = std::clamp(static_cast<int>((hole.y - HoleY.centre + HoleY.travel) / (2 * HoleY.travel) * 6), 0, 5);
      ++cells[row * 6 + column];
    }
    Check(*std::max_element(cells, cells + 36) <= samples * 0.11, "the hole dwells near one place in a 10 minute session");
  }
  // Turns: a glide changes speed by at most 2% of the top speed from one frame to the next. The same run
  // checks that the camera never jumps: place, view direction and roll change by a small step per frame.
  {
    const Scene scene(5, deep);
    const double frameSeconds = 1.0 / 60;
    float worstX = 0, worstY = 0, worstClockX = 0, worstClockY = 0, worstPlace = 0, worstTurn = 0;
    Frame a = scene.At(0), b = scene.At(frameSeconds);
    Pixel holeA = HoleOnScreen(a), holeB = HoleOnScreen(b);
    for (int n = 2; n < 60 * 1200; ++n)
    {
      const Frame c = scene.At(n * frameSeconds);
      const Pixel holeC = HoleOnScreen(c);
      worstX = std::max(worstX, std::fabs(holeC.x - 2 * holeB.x + holeA.x));
      worstY = std::max(worstY, std::fabs(holeC.y - 2 * holeB.y + holeA.y));
      worstClockX = std::max(worstClockX, std::fabs(c.clockX - 2 * b.clockX + a.clockX));
      worstClockY = std::max(worstClockY, std::fabs(c.clockY - 2 * b.clockY + a.clockY));
      worstPlace = std::max(worstPlace, Length(CameraPlace(c) - CameraPlace(b)) / static_cast<float>(c.hole.radius));
      worstTurn = std::max({worstTurn, Length(c.forward - b.forward), Length(c.up - b.up)});
      a = b, b = c;
      holeA = holeB, holeB = holeC;
    }
    const auto step = [&](const Glide& glide) { return 2 * glide.travel / glide.seconds * static_cast<float>(frameSeconds); };
    // The hole place comes from a camera turn in 32-bit floats: allow 0.004 pixels of rounding on top of the 2%.
    Check(worstX <= 0.02f * step(HoleX) + 0.004f && worstY <= 0.02f * step(HoleY) + 0.004f
          && worstClockX <= 0.02f * step(ClockX) && worstClockY <= 0.02f * step(ClockY), "a glide reverses in one frame");
    Check(worstPlace < 1e-3f, "the camera jumps in one frame");
    Check(worstTurn < 1e-3f, "the camera turns in one frame");
  }

  for (std::uint32_t seed : {1u, 2u, 3u, 77u})
  {
    const Scene scene(seed, deep);
    for (int second = 1; second <= 6 * 3600; second += 7)
    {
      const Frame frame = scene.At(second);
      const Pixel hole = HoleOnScreen(frame);
      Check(hole.x >= 150 && hole.x <= ScreenWidth - 150 && hole.y >= 150 && hole.y <= ScreenHeight - 150
            && Dot(frame.hole.direction, frame.forward) > 0.5f, "the hole centre leaves the screen");
      Check(frame.clockX - 60 >= 0 && frame.clockY >= 0 && frame.clockY + 156 <= ScreenHeight, "the clock leaves the screen");
      Check(Near(Length(frame.forward), 1) && Near(Length(frame.up), 1) && Near(Length(frame.right), 1)
            && Near(Dot(frame.forward, frame.up), 0) && Near(Dot(frame.forward, frame.right), 0)
            && Length(Cross(frame.forward, frame.up) - frame.right) < 1e-3f, "the camera axes are not orthonormal");
      const HoleView& view = frame.hole;
      Check(Near(Length(view.direction), 1) && Near(Length(view.x), 1) && Near(Length(view.y), 1) && Near(Length(view.normal), 1)
            && Near(Dot(view.x, view.y), 0) && Near(Dot(view.x, view.normal), 0)
            && Length(Cross(view.x, view.normal) - view.y) < 1e-3f, "the disk frame is not orthonormal");
      Check(Near(view.flow[0].weight + view.flow[1].weight, 1) && std::fabs(view.flow[0].turns) < 14 && std::fabs(view.flow[1].turns) < 14
            && view.flow[0].contrast >= 1 && view.flow[0].contrast < 1.5f, "the disk flow phases are out of range");
      // The camera: a state that exists, outside the disk.
      const double hover = std::sqrt(2 / view.radius);
      Check(std::isfinite(view.radius) && view.radius > 2 && std::fabs(view.speed) < 1 && Near(static_cast<float>(view.speed), static_cast<float>(hover), 1e-6f),
            "the camera cannot exist, or does not hover");
      const Vec3 place = CameraPlace(frame);
      const float height = Dot(place, view.normal), inPlane = std::sqrt(std::max(Dot(place, place) - height * height, 0.0f));
      Check(view.radius > baked::DiskOuter + 8 || (inPlane < baked::DiskInner - 1 && view.radius > baked::DiskInner) || std::fabs(height) > 4,
            "the camera enters the disk");
      Check(frame.target > 0.005f && frame.target <= 0.2f && frame.limit > 0 && frame.limit <= ExposureCap, "the frame sets no usable exposure");
      Check(frame.sky >= 0 && frame.sky <= 1.5f && frame.stars >= 0 && frame.stars <= 1.5f && frame.fade >= 0 && frame.fade <= 1
            && std::isfinite(Length(frame.eye)), "a gain of the frame is out of range");
      if (second % 63 == 1)
      {
        // Path length over one minute in steps of 10 s: a glide that goes there and back still moves.
        float holePath = 0, clockPath = 0;
        Frame before = frame;
        for (int n = 1; n <= 6; ++n)
        {
          const Frame next = scene.At(second + 10.0 * n);
          const Pixel from = HoleOnScreen(before), to = HoleOnScreen(next);
          holePath += std::fabs(to.x - from.x) + std::fabs(to.y - from.y);
          clockPath += std::fabs(next.clockX - before.clockX) + std::fabs(next.clockY - before.clockY);
          before = next;
        }
        const Frame& later = before;
        Check(holePath > 8, "the hole stopped moving");
        Check(clockPath > 4, "the clock stopped moving");
        Check(std::acos(std::min(1.0f, Dot(later.forward, frame.forward))) > 0.01f, "the sky stopped moving");
        Check(std::acos(std::min(1.0f, Dot(later.hole.direction, frame.hole.direction))) > 0.01f, "the camera stopped going round the hole");
      }
    }
  }
  const Frame one = Scene(1, deep).At(0), two = Scene(2, deep).At(0);
  Check(std::fabs(HoleOnScreen(one).x - HoleOnScreen(two).x) + std::fabs(HoleOnScreen(one).y - HoleOnScreen(two).y) > 1
        && Dot(one.forward, two.forward) < 0.9999f, "two launches start at the same place");

  // ---- exposure
  {
    Check(NextExposure(1, 0, 0.045f, 1, 1.0f / 60) == 1.0f, "a black frame lifts the exposure past the limit of the scene");
    float exposure = 1;
    for (int n = 0; n < 2000; ++n) exposure = NextExposure(exposure, 0, 0.045f, 1e9f, 1.0f / 60);
    Check(exposure == ExposureCap, "a black frame does not open the exposure to the cap of the camera");
    for (int n = 0; n < 4000; ++n) exposure = NextExposure(exposure, 1, 0.045f, 1e9f, 1.0f / 60);
    Check(exposure == ExposureFloor, "a white frame does not close the exposure to the floor of the camera");
    Check(NextExposure(8, 0.03f, 0.045f, 2, 1.0f / 60) == 2.0f, "a lower limit of the scene does not pull the exposure down");
    for (float seconds : {1.0f / 240, 1.0f / 60, 1.0f / 20, 0.5f, 30.0f})
      for (float mean : {0.0f, 1e-5f, 0.02f, 0.5f, 1.0f})
      {
        const float next = NextExposure(1, mean, 0.045f, 64, seconds);
        Check(std::isfinite(next) && next >= 0.79f && next <= 1.26f, "the exposure jumps in one frame");
      }
    // A scene that is twice as bright as the target: the meter value arrives two frames late.
    for (float seconds : {1.0f / 60, 1.0f / 30, 1.0f / 10})
    {
      float history[3] = {1, 1, 1};
      bool crossed = false, swings = false;
      for (int n = 0; n < static_cast<int>(3 / seconds); ++n)
      {
        const float mean = 0.09f * history[0];                     // light of the frame drawn two frames ago
        const float next = NextExposure(history[2], mean, 0.045f, 64, seconds);
        crossed |= next < 0.5f;
        swings |= crossed && next > 0.5f * 1.02f;
        history[0] = history[1], history[1] = history[2], history[2] = next;
      }
      Check(std::fabs(history[2] - 0.5f) < 0.01f, "the exposure does not reach the target inside 3 seconds");
      Check(!swings, "the exposure swings round the target");
    }
  }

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
    // StoryAt drops the bodies that do not fit, so a full list is an overflow.
    Check(story.count < MaxBodies && story.spotCount <= 4, "the body list overflows");
    Check(story.activity >= 0.9f && story.activity <= 2.2f, "the disk activity is out of range");
    for (int i = 0; i < story.count; ++i)
    {
      const Body& body = story.bodies[i];
      const float peak = Peak(body.light);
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
      Check(Peak(calm.bodies[i].light) == 0, "Quiet sky still shows the orbiting stars");
  }
  {
    // Ambient off: the gas stands still and no body shows, while the camera goes on.
    const Scene scene(9, still);
    const Frame a = scene.At(100), b = scene.At(160);
    Check(a.pointCount == 0 && b.pointCount == 0 && a.hole.spotCount == 0, "Ambient off still shows story elements in the frame");
    Check(a.hole.flow[0].turns == b.hole.flow[0].turns && a.hole.flow[0].weight == b.hole.flow[0].weight
          && a.hole.flow[1].offset == b.hole.flow[1].offset, "Ambient off still winds the gas");
    Check(std::acos(std::min(1.0f, Dot(a.hole.direction, b.hole.direction))) > 0.01f, "Ambient off stops the camera");
  }

  // ---- story bodies as point lights
  const Scene scene(5, deep);
  for (double t = 0; t < CycleSeconds; t += 11.3)
  {
    const Frame frame = scene.At(t);
    for (int i = 0; i < frame.pointCount; ++i)
    {
      const Point& point = frame.points[i];
      Check(Near(Length(point.direction), 1) && point.lens >= 0 && point.lens <= 4 / static_cast<float>(frame.hole.radius) + 1e-6f
            && std::isfinite(Peak(point.light)) && Peak(point.light) <= PointCap && point.soft >= 0, "a body point is malformed");
    }
  }
  {
    // One body under the disk, 20 masses from the axis. From above, the line of sight crosses the disk.
    Story story;
    story.count = 1;
    story.bodies[0] = {DiskPlace(20, 0.3f, -4), {1, 1, 1}, 0};
    std::array<Point, MaxBodies> above, below, close, falling, edge, far;
    Check(PointsOf(story, DiskPlace(20, 0.3f, 120), true, above) == 1 && PointsOf(story, DiskPlace(20, 0.3f, -120), true, below) == 1,
          "a body does not show to a far hovering camera");
    const float through = Peak(above[0].light) * 124 * 124, direct = Peak(below[0].light) * 116 * 116;
    Check(Near(through / direct, 0.15f, 0.01f), "the disk does not dim a body on the far side of the disk plane");
    Check(PointsOf(story, DiskPlace(0, 0, BodyRange - 0.5f), true, close) == 0, "a body shows to a camera inside the body range");
    Check(PointsOf(story, DiskPlace(0, 0, 120), false, falling) == 0, "a body shows to a camera that does not hover");
    PointsOf(story, DiskPlace(0, 0, -(BodyRange + 0.2f)), true, edge);
    PointsOf(story, DiskPlace(0, 0, -(BodyRange + 12)), true, far);
    Check(TotalLight(edge, 1) < 0.02f * TotalLight(far, 1), "the bodies pop in at the body range");
  }
  if (failures) return 1;
  std::cout << "PASS: scene model\n";
  return 0;
}
