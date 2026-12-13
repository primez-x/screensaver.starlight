// Host checks for the scene model. Each block names the failure the check guards against.
// The camera path of the hour has checks of its own in journey_test.cpp.
//
// Burn-in and layout:
//  - a lit element stops moving, or two glides share a rhythm, so the layout repeats;
//  - the look target stays near one place for a large part of a 10 minute session, so a bright object loads the same pixels.
//    The fall at the end of the hour holds the view on the path; the journey checks limit that time to the fall;
//  - a bright sight that is as large as the travel area of the look target keeps one place of the screen lit: the
//    disc of the red supergiant, the inner disk of the hole or the globe of the planet covers that place for a large
//    part of a 10 minute session (measured in rendered frames: 14% to 22% wear with a slow drift over a small area,
//    7% to 10% with the roam);
//  - a glide reverses in one frame, so the object or the clock bounces like a ball off a wall;
//  - every launch starts at the same place;
//  - the look target or the clock leaves the screen;
//  - the camera axes or the disk frame stop being orthonormal, or change hand, so the picture shears or mirrors;
//  - the hole does not show at the place of the look target while the camera stays at the hole.
// The hour:
//  - a launch starts inside the fall or inside the black seam of the hour;
//  - the frame at a time differs from the frame one hour later;
//  - the picture is lit inside the black seam;
//  - a story event plays while the camera is away from the hole, or closer than the bodies can show;
//  - the story of a frame is not the story of that time of the hour.
// The camera near the hole:
//  - a camera that cannot exist: one that hovers at or inside the horizon, or moves at the speed of light.
//    The light path code throws for such a camera, and an exception that leaves Render() ends Kodi;
//  - the lens state does not fit the motion: a camera on the path does not hover, a camera in the fall does not
//    fall freely after the release, or the bodies and the jet burst show to a camera that falls or comes near;
//  - the clock goes dark in the black seam of the hour, or a frame of the seam still holds the hole;
//  - the glide still moves the view where the path holds the view;
//  - the frame asks for no exposure target, or for more exposure than the camera has.
// The far hole:
//  - the hole bends light in a frame that relates to another object, or beyond the range where the lens ring is under a pixel;
//  - the disk pops in: no point of light stands for the disk where the disk is under a pixel, or the point and the
//    disk both show at full light;
//  - the point of light does not fall with the square of the range;
//  - bodies show to a camera so far away that each body is far under a pixel.
// The ringed planet and the Sun:
//  - the planet is not at the place of the stop, shows at another stop, or a frame holds the planet and the hole;
//  - a near globe draws before a far globe, so a moon behind the planet shows through;
//  - the axes of a globe are not orthonormal, or the planet does not turn round the axis;
//  - a moon leaves the ring plane, sits inside the rings, or breaks Kepler's third law against the other moons;
//  - the camera grazes a moon, or crosses the ring plane inside the rings;
//  - a globe pops in: a globe smaller than a pixel has no point of light, or the disc and the point both show at full light;
//  - the point of light of a moon shows through the planet;
//  - the Sun is not at the origin, shines through the planet, or does not dim behind the rings;
//  - the light of the Sun jumps at the planet, does not fall with the square of the distance, pops out, or still
//    shows where every catalogue star is brighter.
// The nebula:
//  - the nebula is not at the place of the stop, or the cloud turns against the frame of the stop, so the views of
//    the design round do not show;
//  - the frame of the cloud is not orthonormal and right-handed, so the cloud shears or mirrors;
//  - the camera flies through the gas;
//  - the nebula pops in: the cloud shows at full light far away, or does not fade in with the distance;
//  - a small far cloud (nebula or dust) shows at full light before the stop, brighter than the view at the stop;
//  - a frame holds the nebula and the lens of the hole;
//  - the stars of the star group are not at the group, shine without the nebula, or jump.
// The red supergiant:
//  - the stop is not at the catalogue star, so the star shows twice or jumps when the disc takes over;
//  - the disc is not at the place of the stop, pops in, or shows at another stop;
//  - the disc share does not follow the size on the screen, so the point of the star field and the disc do not
//    share the light;
//  - the camera flies into the star;
//  - the camera does not expose for the bright star as the design round set (5% mean light).
// The star cluster:
//  - the stop is not at the centre of the cluster of the star file, so the dust and the stars part;
//  - the dust is not at the place of the stop, pops in, or shows at another stop;
//  - the lamps of the dust are not the brightest members of the cluster, or stand at the wrong places;
//  - the glare of a bright member does not sit on the star.
// The galaxy view:
//  - the sky map or the stars lose light, or the model or the far galaxies show, in the window of another stop;
//  - the model does not take the light that the sky map gives up, or a share jumps, so the band pops;
//  - the camera opens up while the sky map still shows, so the band of the sky flares;
//  - the stars flare in the handover, the opening jumps, or the opening is not full at the top of the rise;
//  - the far galaxies show among the stars at full light;
//  - the Quiet sky style dims the model of the galaxy but not the far galaxies, so the far galaxies come out
//    brighter than in the Deep space style;
//  - the model is not seen from the place of the camera, or the galactic axes are not orthonormal and right-handed
//    with the first axis toward the centre of the galaxy and the third axis north;
//  - the camera does not expose for the galaxy as the design round set (3% mean light).
// Music over the galaxy view:
//  - a kick scatters lights over the whole disk, so the beat reads as random sparkle: a kick must light the bar and
//    the inner arms, and a sharp note the arms out to the rim;
//  - a music light stands in a dark lane between the arms, off the places of the top view;
//  - a kick throws a spray of lights like a firework: one kick gives at most three supernovae, each at one place;
//  - no supernova of a kick shows on the screen;
//  - a supernova lacks the light curve: full light on the first frames, a slow fade, gone inside 2.5 seconds;
//  - a supernova jumps to another place while the camera moves, or pops out when the next kicks arrive;
//  - a sharp note gives blobs in place of twinkles, or the twinkles do not run outward along the arms;
//  - the bass lifts the light of the rim, a sharp note lifts the bar, or the lift flashes the whole galaxy;
//  - the lift holds a value in the last ring, where the renderer repeats that value outward;
//  - the meter follows a kick, so each kick dims the rest of the galaxy;
//  - the meter stays slow while the camera opens up or closes, so the exposure lags behind the handover;
//  - a music light keeps full light while the model fades with the opening or with the Quiet sky style, so a
//    supernova or a twinkle burns out against the dim galaxy;
//  - silence, the release or another stop leaves a light, a lift or a slow meter behind.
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
//  - a point has no unit direction, a lens that cannot be, or more light than the cap;
//  - a body shows to a camera that falls or that is closer than the body range, where the point lens model fails;
//  - the bodies pop in at the body range instead of a fade;
//  - the disk does not dim a body on the far side of the disk plane.
#include "Baked.h"
#include "Journey.h"
#include "Paths.h"
#include "Scene.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>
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
bool Near(float a, float b, float tolerance = 1e-3f) { return std::fabs(a - b) <= tolerance; }
float Peak(const Vec3& light) { return std::max({light.x, light.y, light.z}); }
// Where a direction shows on the 1920 x 1080 layout.
struct Pixel { float x, y; };
Pixel OnScreen(const Frame& frame, const Vec3& direction)
{
  const float depth = Dot(direction, frame.forward);
  return {(ScreenWidth - 1) / 2 + baked::Focal * Dot(direction, frame.right) / depth,
          (ScreenHeight - 1) / 2 - baked::Focal * Dot(direction, frame.up) / depth};
}
// The frame of a launch at a time of the hour, and where the look target of the camera path shows in that frame.
Frame AtHour(const Scene& scene, double hour) { return scene.At(std::fmod(hour - scene.Start() + 2 * HourSeconds, HourSeconds)); }
Pixel Target(const Scene& scene, double seconds, const Frame& frame) { return OnScreen(frame, Narrow(PoseAt(scene.Start() + seconds).forward)); }
float TotalLight(const std::array<Point, MaxBodies>& points, int count)
{
  float total = 0;
  for (int i = 0; i < count; ++i) total += Peak(points[i].light);
  return total;
}
// The first stop at the hole, and a time of that stop with the camera at rest near the hole.
int HoleStop()
{
  for (int index = 0; index < StopCount; ++index)
    if (StopAt(index).object == Object::Hole) return index;
  return 0;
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

  // Dwell: split the travel area of the look target into 6 x 6 cells. In a 10 minute session no cell may hold the
  // target for more than 11% of the time (66 s); an even spread gives 2.8%.
  for (std::uint32_t seed = 1; seed <= 24; ++seed)
  {
    const Scene scene(seed, deep);
    int cells[36] = {};
    const int samples = 1200;
    for (int n = 0; n < samples; ++n)
    {
      // Frames of the fall and of the black seam do not count: the view holds the path there.
      const Frame frame = scene.At(n * 0.5);
      if (frame.fade == 0 || PoseAt(scene.Start() + n * 0.5).steady > 0) continue;
      const Pixel target = Target(scene, n * 0.5, frame);
      const int column = std::clamp(static_cast<int>((target.x - HoleX.centre + HoleX.travel) / (2 * HoleX.travel) * 6), 0, 5);
      const int row = std::clamp(static_cast<int>((target.y - HoleY.centre + HoleY.travel) / (2 * HoleY.travel) * 6), 0, 5);
      ++cells[row * 6 + column];
    }
    Check(*std::max_element(cells, cells + 36) <= samples * 0.11, "the look target dwells near one place in a 10 minute session");
  }
  // Cover: no place of the screen lies inside the bright disc of a close sight for more than 135 s of any 10 minutes
  // of the hour. Places are the middles of cells of 40 pixels. The roam gives 97 to 115 s; the slow drift over the
  // right part of the screen gave 220 to 283 s. Frames of the fall do not count: the view holds the path there.
  for (std::uint32_t seed = 1; seed <= 24; ++seed)
  {
    const Scene scene(seed, deep);
    constexpr int columns = 48, rows = 27;
    static float minutes[60][columns * rows];
    std::fill(&minutes[0][0], &minutes[0][0] + 60 * columns * rows, 0.0f);
    for (int second = 0; second < static_cast<int>(HourSeconds); ++second)
    {
      const Frame frame = scene.At(second);
      if (frame.fade == 0 || PoseAt(scene.Start() + second).steady > 0) continue;
      // Direction and radius in pixels of each bright disc: the star, the inner disk of the hole, the planet.
      std::pair<Vec3, float> discs[3];
      int count = 0;
      if (frame.star.disc > 0) discs[count++] = {Unit(frame.star.centre), baked::Focal / Length(frame.star.centre)};
      if (frame.hole.radius > 0 && frame.hole.disk > 0) discs[count++] = {frame.hole.direction, baked::Focal * 10 / static_cast<float>(frame.hole.radius)};
      for (int i = 0; i < frame.planet.count; ++i)
        if (!frame.planet.globes[i].moon)
          discs[count++] = {Unit(frame.planet.globes[i].centre), baked::Focal * frame.planet.globes[i].scale / Length(frame.planet.globes[i].centre)};
      float* cells = minutes[static_cast<int>(std::fmod(scene.Start() + second, HourSeconds)) / 60];
      for (int n = 0; n < count; ++n)
      {
        const float radius = discs[n].second;
        if (radius < 20 || Dot(discs[n].first, frame.forward) <= 0) continue;
        const Pixel centre = OnScreen(frame, discs[n].first);
        for (int row = 0; row < rows; ++row)
          for (int column = 0; column < columns; ++column)
          {
            const float dx = column * 40 + 20 - centre.x, dy = row * 40 + 20 - centre.y;
            if (dx * dx + dy * dy < radius * radius) cells[row * columns + column] += 1;
          }
      }
    }
    float worst = 0;
    for (int start = 0; start < 60; ++start)
      for (int cell = 0; cell < columns * rows; ++cell)
      {
        float seconds = 0;
        for (int k = 0; k < 10; ++k) seconds += minutes[(start + k) % 60][cell];
        worst = std::max(worst, seconds);
      }
    Check(worst <= 135, "a bright sight covers one place of the screen for a large part of a 10 minute session");
  }
  // Turns: a glide changes speed by at most 2% of the top speed from one frame to the next.
  {
    const Scene scene(5, deep);
    const double frameSeconds = 1.0 / 60;
    float worstX = 0, worstY = 0, worstClockX = 0, worstClockY = 0;
    Frame a = scene.At(0), b = scene.At(frameSeconds);
    Pixel targetA = Target(scene, 0, a), targetB = Target(scene, frameSeconds, b);
    for (int n = 2; n < 60 * 1200; ++n)
    {
      const Frame c = scene.At(n * frameSeconds);
      const Pixel targetC = Target(scene, n * frameSeconds, c);
      // The look target jumps back to the glide place inside the black seam: lit frames only.
      if (a.fade > 0 && b.fade > 0 && c.fade > 0)
      {
        worstX = std::max(worstX, std::fabs(targetC.x - 2 * targetB.x + targetA.x));
        worstY = std::max(worstY, std::fabs(targetC.y - 2 * targetB.y + targetA.y));
      }
      worstClockX = std::max(worstClockX, std::fabs(c.clockX - 2 * b.clockX + a.clockX));
      worstClockY = std::max(worstClockY, std::fabs(c.clockY - 2 * b.clockY + a.clockY));
      a = b, b = c;
      targetA = targetB, targetB = targetC;
    }
    const auto step = [&](const Glide& glide) { return 2 * glide.travel / glide.seconds * static_cast<float>(frameSeconds); };
    // The target place comes from a camera turn in 32-bit floats: allow 0.004 pixels of rounding on top of the 2%.
    Check(worstX <= 0.02f * step(HoleX) + 0.004f && worstY <= 0.02f * step(HoleY) + 0.004f
          && worstClockX <= 0.02f * step(ClockX) && worstClockY <= 0.02f * step(ClockY), "a glide reverses in one frame");
  }

  for (std::uint32_t seed : {1u, 2u, 3u, 77u})
  {
    const Scene scene(seed, deep);
    for (int second = 1; second <= 2 * 3600; second += 7)
    {
      const Frame frame = scene.At(second);
      const Pose pose = PoseAt(scene.Start() + second);
      const Pixel target = Target(scene, second, frame);
      Check(target.x >= 150 && target.x <= ScreenWidth - 150 && target.y >= 150 && target.y <= ScreenHeight - 150, "the look target leaves the screen");
      Check(frame.clockX - 60 >= 0 && frame.clockY >= 0 && frame.clockY + 156 <= ScreenHeight, "the clock leaves the screen");
      Check(Near(Length(frame.forward), 1) && Near(Length(frame.up), 1) && Near(Length(frame.right), 1)
            && Near(Dot(frame.forward, frame.up), 0) && Near(Dot(frame.forward, frame.right), 0)
            && Length(Cross(frame.forward, frame.up) - frame.right) < 1e-3f, "the camera axes are not orthonormal");
      Check(frame.target > 0.005f && frame.target <= 0.2f && frame.limit > 0 && frame.limit <= ExposureCap, "the frame sets no usable exposure");
      Check(frame.sky >= 0 && frame.sky <= 1.5f && frame.stars >= 0 && frame.stars <= 4 && frame.fade >= 0 && frame.fade <= 1
            && std::isfinite(Length(frame.eye)), "a gain of the frame is out of range");
      Check(Length(frame.eye - Narrow(pose.eye)) <= 1e-4f * (1 + Length(frame.eye)), "the frame is not at the place of the camera path");
      const HoleView& view = frame.hole;
      const bool atHole = StopAt(pose.stop).object == Object::Hole;
      Check(view.radius == 0 || (atHole && view.radius < HoleFar), "the hole bends light far from the hole");
      Check(!atHole || pose.range >= HoleFar || pose.fade == 0 || view.radius > 0, "the hole is missing from a frame near the hole");
      Check(pose.fade > 0 || (view.radius == 0 && frame.pointCount == 0), "a frame of the black seam still holds the hole");
      Check(pose.steady < 1 || Length(frame.forward - Narrow(pose.forward)) < 1e-6f, "the glide still moves the view where the path holds the view");
      // After the fade-in of the launch (2.5 s) the clock stays lit; the scene is black in the seam.
      Check((second < 3 || frame.clockFade == 1) && (pose.fade > 0 || frame.fade == 0), "the clock goes dark in the black seam, or the scene stays lit");
      if (view.radius > 0)
      {
        Check(Near(Length(view.direction), 1) && Near(Length(view.x), 1) && Near(Length(view.y), 1) && Near(Length(view.normal), 1)
              && Near(Dot(view.x, view.y), 0) && Near(Dot(view.x, view.normal), 0)
              && Length(Cross(view.x, view.normal) - view.y) < 1e-3f, "the disk frame is not orthonormal");
        Check(Near(view.flow[0].weight + view.flow[1].weight, 1) && std::fabs(view.flow[0].turns) < 14 && std::fabs(view.flow[1].turns) < 14
              && view.flow[0].contrast >= 1 && view.flow[0].contrast < 1.5f, "the disk flow phases are out of range");
        // The lens state: a hover on the path, free fall after the release, and between the two the stated share
        // of the free-fall speed (the proper radial speed in the frame of free fall is gamma (w - beta)).
        const double beta = std::sqrt(2 / view.radius), gamma = 1 / std::sqrt(1 - view.speed * view.speed);
        Check(std::isfinite(view.radius) && view.radius > 0 && std::fabs(view.speed) < 1, "the camera cannot exist");
        Check(pose.release > 0 || (view.radius > 2 && view.speed == beta), "a camera on the path does not hover");
        Check(pose.release < 1 || view.speed == 0, "the camera does not fall freely after the release");
        Check(std::fabs(gamma * (view.speed - beta) + pose.release * beta) < 1e-9, "the lens state does not fit the speed of the fall");
        Check((pose.release == 0 && view.radius > BodyRange) || (frame.pointCount == 0 && view.jet == 0) || view.disk < 1,
              "bodies or the jet burst show to a camera that falls or comes near");
        Check(view.radius == pose.range && Length(view.direction + Narrow(pose.away)) < 1e-5f, "the hole is not where the camera path has the hole");
        Check(view.disk >= 0 && view.disk <= 1 && (view.radius > DiskNear || view.disk == 1) && (view.radius < DiskFar || view.disk == 0),
              "the disk share does not follow the range");
        if (view.disk > 0)
        {
          const Story story = StoryAt(scene.Start() + second, deep);
          Check(view.spotCount == story.spotCount && Near(view.activity, story.activity) && (view.radius < BodyRange + 6 || Near(view.jet, story.jet))
                && (view.spotCount == 0 || Near(view.spots[0].azimuth, story.spots[0].azimuth)), "the story of the frame is not the story of that time of the hour");
        }
        // At the stop, before the turn to the next stop, the hole shows at the place of the look target.
        if (!pose.flight && Length(Narrow(pose.forward) + Narrow(pose.away)) < 1e-5f)
        {
          const Pixel hole = OnScreen(frame, view.direction);
          Check(std::fabs(hole.x - target.x) < 0.05f && std::fabs(hole.y - target.y) < 0.05f, "the hole does not show at the place of the look target");
        }
      }
      if (second % 63 == 1)
      {
        // Path length over one minute in steps of 10 s: a glide that goes there and back still moves.
        float targetPath = 0, clockPath = 0;
        Frame before = frame;
        Pixel from = target;
        bool glides = pose.steady == 0;
        for (int n = 1; n <= 6; ++n)
        {
          const Frame next = scene.At(second + 10.0 * n);
          const Pixel to = Target(scene, second + 10.0 * n, next);
          targetPath += std::fabs(to.x - from.x) + std::fabs(to.y - from.y);
          clockPath += std::fabs(next.clockX - before.clockX) + std::fabs(next.clockY - before.clockY);
          glides = glides && PoseAt(scene.Start() + second + 10.0 * n).steady == 0;
          before = next, from = to;
        }
        Check(!glides || targetPath > 8, "the look target stopped moving");
        Check(clockPath > 4, "the clock stopped moving");
      }
    }
  }
  const Scene launchOne(1, deep), launchTwo(2, deep);
  const Frame one = launchOne.At(0), two = launchTwo.At(0);
  Check(std::fabs(launchOne.Start() - launchTwo.Start()) > 1 && std::fabs(one.clockX - two.clockX) + std::fabs(one.clockY - two.clockY) > 1,
        "two launches start at the same place");

  // ---- the hour
  {
    double low = HourSeconds, high = 0;
    for (std::uint32_t seed = 1; seed <= 400; ++seed)
    {
      const double start = Scene(seed, deep).Start();
      Check(start >= 0 && start < LaunchEnd, "a launch starts inside the fall or the black seam");
      low = std::min(low, start), high = std::max(high, start);
    }
    Check(low < 120 && high > LaunchEnd - 120, "the launches do not spread over the hour");
    Check(LaunchEnd <= SeamStart - SeamFade, "a launch can start inside the black seam");
    const Scene scene(7, deep);
    for (double hour : {40.0, 700.0, 1000.0, 1900.0, 2300.0, 2700.0, 3000.0, 3300.0})
    {
      const Frame a = AtHour(scene, hour), b = scene.At(std::fmod(hour - scene.Start() + 2 * HourSeconds, HourSeconds) + HourSeconds);
      // The camera path and the story loop with the hour. The glides of the look target and the clock do not: their
      // periods spread the picture over the screen from hour to hour.
      Check(Length(a.eye - b.eye) <= 1e-4f * (1 + Length(a.eye)) && a.hole.radius == b.hole.radius && a.hole.disk == b.hole.disk
            && a.pointCount == b.pointCount && a.hole.spotCount == b.hole.spotCount && Near(a.hole.activity, b.hole.activity),
            "the frame differs from the frame one hour later");
    }
    for (double hour = SeamStart + 0.5; hour < HourSeconds; hour += 1.7) Check(AtHour(scene, hour).fade == 0, "the picture is lit inside the black seam");
    // Story events play in front of the camera: at the hole, and no closer than the bodies can show.
    const auto atHole = [](double hour)
    {
      const Pose pose = PoseAt(hour);
      return StopAt(pose.stop).object == Object::Hole && !pose.flight && pose.range > BodyRange + 6 && pose.range < 600;
    };
    for (double hour = CloudStart; hour < CloudStart + 250; hour += 5) Check(atHole(hour), "the gas cloud falls in while the camera is away");
    for (double hour = DisruptionStart; hour < DisruptionStart + 225; hour += 5) Check(atHole(hour), "the star is torn while the camera is away");
    for (double hour = ArrivalStart; hour < ArrivalStart + 90; hour += 5) Check(atHole(hour), "the new star arrives while the camera is away");
    for (double start : ShowerStart)
      for (double hour = start; hour < start + 40; hour += 5) Check(atHole(hour), "a swarm of small bodies falls in while the camera is away");
  }

  // Planet maps must differ. Keep the central field in local coordinates down to the horizon.
  {
    const Scene scene(7, deep);
    const Frame jupiter = AtHour(scene, 465), proxima = AtHour(scene, 742);
    Check(jupiter.planet.count >= 2 && jupiter.planet.surface == Surface::Jupiter, "Jupiter and Io are missing");
    Check(proxima.planet.count == 1 && proxima.planet.surface == Surface::Proxima, "Proxima b is missing");
    Check(proxima.planet.colour[0] > 2 * proxima.planet.colour[2], "Proxima b lacks red dwarf light");
    const Story gas = StoryAt(CloudStart + 128, deep);
    int wisps = 0, diffuse = 0;
    for (int k = 0; k < gas.count; ++k)
    {
      if (gas.bodies[k].soft > 2 && gas.bodies[k].soft < 6) ++wisps;
      if (gas.bodies[k].soft > 8) ++diffuse;
    }
    Check(wisps > 50 && diffuse > 50, "the tidal cloud needs fine strands and diffuse gas");
    const Frame saturn = AtHour(scene, 115);
    const auto seesLight = [](const Frame& frame, const Vec3d& towards)
    {
      for (int i = 0; i < frame.pointCount; ++i)
        if (Dot(frame.points[i].direction, Narrow(Unit(towards))) > .999999f && Peak(frame.points[i].light) > 0) return true;
      return false;
    };
    Check(seesLight(saturn, StopAt(1).place - PoseAt(115).eye), "Jupiter disappears while Saturn has focus");
    Check(seesLight(jupiter, StopAt(0).place - PoseAt(465).eye), "Saturn disappears while Jupiter has focus");
    Check(seesLight(proxima, StopAt(2).place + StopAt(2).node * 2.35e-7 - PoseAt(742).eye),
          "the red dwarf that lights Proxima b is missing");
    Check(AtHour(scene, 100).nucleus == 0, "the nuclear sky leaks into the Solar System");
    float last = 0;
    for (double t = 2330; t < FallStart; t += 0.25)
    {
      const Frame frame = AtHour(scene, t);
      Check(frame.nucleus >= last && frame.nucleus <= 1 && frame.nucleus - last < 0.02f, "nuclear field pops or reverses");
      last = frame.nucleus;
      if (frame.hole.radius > 0)
        Check(std::fabs(Length(frame.nuclearEye) / MassParsec - frame.hole.radius) < 2e-5 * frame.hole.radius,
              "the nuclear field loses camera precision near Sagittarius A*");
    }
    Check(last == 1 && AtHour(scene, 2990).hole.disk > 0, "the central field or the disk never appears");
    for (double t : {0., 1., 180., 3599.9, 3600., 7200.})
    {
      const Frame orbit = scene.Orbit(t);
      Check(orbit.nucleus == 1 && orbit.hole.radius >= 65 && orbit.hole.radius <= 150 &&
            orbit.hole.disk == 1 && orbit.pointCount == 0 && orbit.fade == 1, "music orbit leaves the central region");
    }
  }

  // The first resolved disk must stay near the flight axis across launch phases.
  for (unsigned seed : {1u, 7u, 42u, 87u})
  {
    const Scene scene(seed, deep);
    for (int t = 2850; t <= 2920; ++t)
    {
      const Frame f = AtHour(scene, t);
      const Pixel p = OnScreen(f, f.hole.direction);
      Check(std::fabs(p.x - 960) < 180 && std::fabs(p.y - 540) < 100, "the disk drifts across the approach");
    }
  }

  // Kicks and treble must excite separate stars. An attack must survive the galaxy cache,
  // recoil once, then release without moving the sky, retriggering or crossing the seam.
  {
    const Scene scene(1, deep);
    const Frame field = AtHour(scene, 957), galaxy = AtHour(scene, 2150);
    MusicResponse music;
    StarlightAudio audio{};
    audio.bassSerial = 1;
    audio.bassHit = .9f;
    bool outward = false, inward = false;
    for (int i = 0; i < 160; ++i)
    {
      if (i == 12) audio.transientSerial = 1, audio.transientHit = .8f;
      music.Advance(audio, 1.f / 60);
      Frame stars = field, arms = galaxy, black = AtHour(scene, 3590);
      music.Apply(stars);
      music.Apply(arms);
      music.Apply(black);
      if (i == 0)
        Check(stars.pulse.x > .6f && stars.pulse.y == 0 && arms.pointCount > galaxy.pointCount,
              "bass misses the first frame of the star field or the galaxy");
      if (i == 12) Check(stars.pulse.y > .5f, "short treble attack lost");
      outward |= stars.pulse.z > .25f;
      inward |= stars.pulse.z < -.02f;
      Check(stars.stars == field.stars && arms.galaxy.gain == galaxy.galaxy.gain && Length(stars.forward - field.forward) == 0,
            "music flashes or shakes the entire view");
      Check(black.pointCount == 0 && Length(black.pulse) == 0, "music leaks into the seam");
      if (i == 159) Check(Length(stars.pulse) < .001f && arms.pointCount == galaxy.pointCount, "held event repeats");
    }
    Check(outward && inward, "the field lacks a kick and recoil");
  }

  // Music over the galaxy view. A light stands in the plane of the galaxy: the place follows from the direction.
  {
    struct Light { float x, y, peak, soft; };
    const auto lights = [](const Frame& base, const Frame& frame)
    {
      std::vector<Light> found;
      const GalaxyView& g = frame.galaxy;
      for (int n = base.pointCount; n < frame.pointCount; ++n)
      {
        const Point& p = frame.points[n];
        const Vec3 d{Dot(p.direction, g.x), Dot(p.direction, g.y), Dot(p.direction, g.z)};
        const Vec3 place = g.eye - d * (g.eye.z / d.z);
        const Pixel pixel = OnScreen(frame, p.direction);
        Check(std::fabs(Length(p.direction) - 1) < 1e-4f && p.lens < 0 && Peak(p.light) <= PointCap, "a music light has no unit direction, a lens, or more light than the cap");
        Check(pixel.x > -64 && pixel.x < ScreenWidth + 64 && pixel.y > -64 && pixel.y < ScreenHeight + 64, "a music light stands far off the screen");
        auto same = std::find_if(found.begin(), found.end(), [&](const Light& l) { return std::hypot(l.x - place.x, l.y - place.y) < .03f; });
        if (same == found.end()) found.push_back({place.x, place.y, Peak(p.light), p.soft});
        else same->peak += Peak(p.light), same->soft = std::max(same->soft, p.soft);
      }
      return found;
    };
    const auto radius = [](const Light& l) { return std::hypot(l.x - 8, l.y); };
    const auto baked = [](const Light& l, const float (*places)[2], int count)
    {
      for (int n = 0; n < count; ++n)
        if (std::hypot(l.x - places[n][0], l.y - places[n][1]) < .03f) return true;
      return false;
    };
    const auto ring = [](float kiloparsecs) { return static_cast<int>(kiloparsecs * GalaxyRings / GalaxyReach); };
    std::vector<float> bassRadii, trebleRadii;
    for (unsigned seed : {1u, 7u, 42u})
      for (double hour : {2010., 2080., 2150., 2260., 2330.})
      {
        const Scene scene(seed, deep);
        const Frame galaxy = AtHour(scene, hour);
        // Kicks alone.
        MusicResponse music;
        StarlightAudio audio{};
        audio.bass = audio.loudness = .8f, audio.bassHit = .9f;
        for (int kick = 0; kick < 12; ++kick)
        {
          Frame before = galaxy;
          music.Apply(before);
          const auto old = lights(galaxy, before);
          ++audio.bassSerial;
          music.Advance(audio, 1.f / 60);
          Frame frame = galaxy;
          music.Apply(frame);
          const auto all = lights(galaxy, frame);
          // The supernovae of this kick are the places that held no light on the frame before.
          int fresh = 0;
          float top = 0;
          for (const Light& l : all)
          {
            Check(baked(l, baked::GalaxyDensePlaces, baked::GalaxyDense), "a supernova stands off the dense places of the top view");
            if (std::any_of(old.begin(), old.end(), [&](const Light& o) { return std::hypot(l.x - o.x, l.y - o.y) < .03f; })) continue;
            ++fresh, top = std::max(top, l.peak);
            bassRadii.push_back(radius(l));
          }
          Check(top > 40 && fresh >= 1 && fresh <= 3, "a kick gives no supernova on the screen, or a spray of lights");
          const auto& lift = frame.galaxy.lift;
          Check(lift[ring(.5f)] > .15f && lift[ring(1.5f)] > .08f, "the bass fails to lift the bar");
          Check(*std::max_element(lift.begin() + ring(8), lift.end()) == 0, "the bass lifts the light of the rim");
          Check(*std::max_element(lift.begin(), lift.end()) <= .8f, "the lift flashes the galaxy");
          Check(frame.meter < .2f && frame.galaxy.gain == galaxy.galaxy.gain, "the meter follows a kick, or music changes the gain of the model");
          for (int n = 0; n < 17; ++n) music.Advance(audio, 1.f / 60);
        }
        // Sharp notes alone.
        music = {}, audio = {};
        audio.high = .6f, audio.loudness = .5f, audio.transientHit = .9f;
        for (int note = 0; note < 12; ++note)
        {
          ++audio.transientSerial;
          float reach = 0, lastPeak = 0;
          for (int n = 0; n < 18; ++n)
          {
            music.Advance(audio, 1.f / 60);
            Frame frame = galaxy;
            music.Apply(frame);
            const auto& lift = frame.galaxy.lift;
            Check(*std::max_element(lift.begin(), lift.begin() + ring(2)) == 0, "a sharp note lifts the bar");
            Check(*std::max_element(lift.begin(), lift.end()) <= .8f && lift.back() == 0, "the lift flashes the galaxy or holds a value in the last ring");
            for (const Light& l : lights(galaxy, frame))
            {
              Check(baked(l, baked::GalaxyArmPlaces, baked::GalaxyArms), "a twinkle stands off the arm places of the top view");
              Check(l.soft <= 2.5f, "a sharp note gives blobs in place of twinkles");
              trebleRadii.push_back(radius(l));
            }
            if (note == 0)
            {
              const float peak = static_cast<float>(std::max_element(lift.begin(), lift.end()) - lift.begin()) * GalaxyReach / GalaxyRings;
              if (n == 0) Check(lift[ring(5)] > .03f, "a sharp note misses the first frame of the arms");
              if (n > 0 && n < 14) Check(peak >= lastPeak, "the ripple of a sharp note runs inward");
              lastPeak = peak, reach = std::max(reach, peak);
            }
          }
          if (note == 0) Check(reach > 11, "the ripple of a sharp note stops short of the outer arms");
        }
      }
    std::sort(bassRadii.begin(), bassRadii.end());
    std::sort(trebleRadii.begin(), trebleRadii.end());
    Check(!bassRadii.empty() && bassRadii[bassRadii.size() / 2] < 4.2f && bassRadii.back() < 9, "kicks scatter supernovae over the whole disk");
    Check(!trebleRadii.empty() && trebleRadii.front() > 3.5f && trebleRadii[trebleRadii.size() / 2] > 6.5f, "sharp notes crowd the bar in place of the arms");

    // One supernova through the life, with the camera on the move.
    const Scene scene(7, deep);
    MusicResponse music;
    StarlightAudio audio{};
    audio.bassSerial = 1, audio.bassHit = .7f;
    std::vector<Light> first;
    float top = 0, last = 0;
    for (int n = 0; n < 160; ++n)
    {
      music.Advance(audio, 1.f / 60);
      const Frame galaxy = scene.At(std::fmod(2200 - scene.Start() + 2 * HourSeconds, HourSeconds) + n / 60.);
      Frame frame = galaxy;
      music.Apply(frame);
      const auto all = lights(galaxy, frame);
      float light = 0;
      for (const Light& l : all) light = std::max(light, l.peak);
      if (n == 0) Check(!all.empty() && all.size() <= 3, "a kick misses the first frame of the galaxy, or throws a spray of lights"), first = all;
      for (const Light& l : all)
        Check(std::any_of(first.begin(), first.end(), [&](const Light& f) { return std::hypot(l.x - f.x, l.y - f.y) < .03f; }),
              "a supernova jumps to another place while the camera moves");
      if (n > 0 && n < 6) Check(light >= .4f * top, "a supernova lacks the first frames");
      if (n >= 12) Check(light <= last * 1.001f, "a supernova lights up again in the fade");
      if (n == 48) Check(light > .02f * top && light < .5f * top, "a supernova lacks the slow fade");
      if (n == 150) Check(all.empty(), "a supernova outlives 2.5 seconds");
      top = std::max(top, light), last = light;
    }

    // Kicks at the highest rate of the detector: each supernova keeps one place and fades out before the slot serves again.
    {
      MusicResponse fast;
      StarlightAudio beat{};
      beat.bass = beat.loudness = .8f, beat.bassHit = .8f;
      std::vector<Light> before;
      for (int n = 0; n < 420; ++n)
      {
        if (n % 9 == 0) ++beat.bassSerial;
        fast.Advance(beat, 1.f / 60);
        const Frame galaxy = scene.At(std::fmod(2200 - scene.Start() + 2 * HourSeconds, HourSeconds) + n / 60.);
        Frame frame = galaxy;
        fast.Apply(frame);
        const auto now = lights(galaxy, frame);
        for (const Light& l : before)
          if (l.peak > 1.5f)
            Check(std::any_of(now.begin(), now.end(), [&](const Light& m) { return std::hypot(l.x - m.x, l.y - m.y) < .03f && m.peak > .5f * l.peak; }),
                  "a supernova jumps or pops out under fast kicks");
        before = now;
      }
    }

    // The opening of the camera and the Quiet sky style. A music light must keep the proportion to the model, and
    // the meter must run at the full rate while the exposure follows the opening.
    {
      const auto brightest = [&](const Scene& launch, double hour, float& meter, float& gain)
      {
        MusicResponse response;
        StarlightAudio hit{};
        hit.bass = hit.loudness = .8f, hit.bassHit = hit.transientHit = .9f, hit.bassSerial = hit.transientSerial = 1;
        response.Advance(hit, 1.f / 60);
        const Frame idle = AtHour(launch, hour);
        Frame frame = idle;
        response.Apply(frame);
        float peak = 0;
        for (const Light& l : lights(idle, frame)) peak = std::max(peak, l.peak);
        meter = frame.meter, gain = idle.galaxy.gain;
        return peak;
      };
      Settings quietSky = deep;
      quietSky.deep = false;
      float meter = 0, gain = 0, topGain = 0;
      const float top = brightest(scene, 2150, meter, topGain);
      Check(meter < .2f && AtHour(scene, 2150).galaxy.open == 1, "the meter follows a kick in the settled view of the galaxy");
      const float quiet = brightest(Scene(7, quietSky), 2150, meter, gain);
      Check(Near(quiet / top, gain / topGain, .02f) && gain < .5f * topGain && meter < .2f, "music lights ignore the Quiet sky style");
      for (double hour : {1962., 1968., 2364., 2372., 2385., 2400.})
      {
        const float peak = brightest(scene, hour, meter, gain);
        Check(AtHour(scene, hour).galaxy.open < .97f && meter == 1, "the meter stays slow while the camera opens up or closes");
        Check(peak <= 1.05f * top * gain / topGain, "a music light keeps full light while the model fades with the opening");
      }
    }

    // Silence, the release and the other stops.
    Frame field = AtHour(scene, 957), base = AtHour(scene, 2150), still = base;
    music.Apply(field);
    Check(field.meter == 1 && field.pointCount == AtHour(scene, 957).pointCount, "music over the galaxy leaks into another stop");
    MusicResponse quiet;
    quiet.Advance({}, 1.f / 60);
    quiet.Apply(still);
    Check(still.pointCount == base.pointCount && still.meter == 1 && *std::max_element(still.galaxy.lift.begin(), still.galaxy.lift.end()) == 0,
          "silence lights the galaxy or slows the meter");
    audio.bass = audio.high = audio.loudness = audio.transientHit = 1, audio.transientSerial = 1, ++audio.bassSerial;
    music.Advance(audio, 1.f / 60);
    for (int n = 0; n < 240; ++n) music.Advance({}, 1.f / 60);
    Frame after = base;
    music.Apply(after);
    Check(after.pointCount == base.pointCount && after.meter == 1 && *std::max_element(after.galaxy.lift.begin(), after.galaxy.lift.end()) < 1e-3f,
          "the release leaves a light, a lift or a slow meter behind");
  }

  // The orbit must move the viewpoint, keep the shadow near the centre and retain some panel drift.
  for (unsigned seed : {1u, 7u, 42u})
  {
    const Scene scene(seed, deep);
    float minX = 1920, maxX = 0;
    for (int n = 0; n < 600; ++n)
    {
      const Frame f = scene.Orbit(n);
      const float z = Dot(f.forward, f.hole.direction);
      const float x = baked::Focal * Dot(f.right, f.hole.direction) / z;
      const float y = baked::Focal * Dot(f.up, f.hole.direction) / z;
      minX = std::min(minX, x), maxX = std::max(maxX, x);
      Check(std::fabs(x) < 150 && std::fabs(y) < 95, "music orbit tracks across the screen");
      Check(Dot(f.hole.direction, scene.Orbit(n + 12).hole.direction) < .986f, "camera barely orbits the disk");
      Check(std::fabs(Dot(f.forward, f.right)) < 1e-5f && Length(Cross(f.right, f.forward) - f.up) < 1e-5f,
            "music camera axes shear");
    }
    Check(maxX - minX > 120, "the orbit pins bright gas to the same pixels");
  }
  // A fast bass line must light gas on the first frame of each hit. A held level must never replay a hit.
  {
    const Scene scene(7, deep);
    MusicResponse music;
    StarlightAudio audio{};
    audio.bass = audio.bassHit = audio.loudness = 1;
    const Frame base = scene.Orbit(0);
    for (int n = 0; n < 180; ++n)
    {
      if (n < 60 && n % 12 == 0) ++audio.bassSerial;
      music.Advance(audio, 1.f / 60);
      Frame frame = base;
      music.Apply(frame);
      if (n < 60 && n % 12 == 0)
        Check(frame.hole.spotCount && frame.hole.spots[0].gain > 1, "a kick starts late or misses the disk");
      Check(frame.hole.activity <= base.hole.activity + .12f, "a kick flashes the whole disk");
      if (n == 179) Check(frame.hole.spotCount == 0, "a held bass line retriggers gas");
    }
    audio = {};
    audio.transientSerial = 1;
    audio.transientHit = 1;
    music.Advance(audio, 1.f / 60);
    Frame attack = base;
    music.Apply(attack);
    Check(attack.hole.jet > 1, "a short transient disappears before the next display frame");
  }

  // Silence, held serials and the hourly seam must never trigger a burst or move the camera.
  {
    const Scene scene(21, deep);
    MusicResponse music;
    StarlightAudio audio{};
    Frame still = scene.Orbit(10);
    music.Advance(audio, .02f);
    music.Apply(still);
    Check(still.hole.jet == 0 && still.hole.spotCount == 0, "silence triggers a music event");
    audio.bass = audio.high = audio.loudness = audio.bassHit = audio.transientHit = 1;
    audio.bassSerial = audio.transientSerial = 1;
    for (int n = 0; n < 6; ++n) music.Advance(audio, 1.f / 60);
    Frame pulse = scene.Orbit(10);
    music.Apply(pulse);
    Check(pulse.hole.jet > .1f && pulse.hole.spotCount == 1 && pulse.hole.spots[0].gain > 1 &&
          pulse.hole.activity > still.hole.activity, "music fails to excite the disk or repeats a held beat");
    Check(Length(pulse.forward - still.forward) == 0 && pulse.hole.radius == still.hole.radius &&
          pulse.limit == still.limit && pulse.stars == still.stars, "beats move the orbit or pump the background");
    Frame visit = AtHour(scene, 3300), dark = AtHour(scene, 3590), moon = AtHour(scene, 465);
    const float activity = visit.hole.activity, sunlight = moon.planet.starLight;
    music.Apply(visit);
    music.Apply(dark);
    music.Apply(moon);
    Check(visit.hole.activity > activity && visit.hole.spotCount <= 4 && moon.planet.starLight > sunlight &&
          dark.hole.radius == 0 && dark.fade == 0, "music lost the voyage or broke the seam");
    for (int n = 0; n < 360; ++n) music.Advance({}, 1.f / 60);
    Frame quiet = scene.Orbit(16);
    music.Apply(quiet);
    Check(quiet.hole.jet == 0 && quiet.hole.spotCount == 0, "music never releases after silence");
  }

  // ---- the ringed planet and the Sun
  {
    const Scene scene(3, deep);
    int planetStop = 0;
    while (StopAt(planetStop).object != Object::Planet) ++planetStop;
    const Stop& stop = StopAt(planetStop);
    const double leave = stop.keys[stop.count - 1].time;
    // Light of the free points of a frame within 0.1 degrees of a direction.
    const auto pointLight = [](const Frame& frame, const Vec3& direction)
    {
      float light = 0;
      for (int i = 0; i < frame.pointCount; ++i)
        if (frame.points[i].lens < 0 && Dot(frame.points[i].direction, direction) > 0.9999985f) light += Peak(frame.points[i].light);
      return light;
    };
    bool hidden = false, shown = false, discs = false, points = false, moonDisc = false;
    float sunBefore = -1, wholePoint = 0, partPoint = 0;
    int wholePoints = 0, partPoints = 0;
    Vec3 primeBefore{};
    for (double hour = 0.25; hour < leave + 60; hour += 0.25)
    {
      const Frame frame = AtHour(scene, hour);
      const Pose pose = PoseAt(hour);
      const PlanetView& view = frame.planet;
      Check(frame.hole.radius == 0, "a frame holds the planet and the hole");
      const Vec3d toPlanet = (stop.place - pose.eye) * (1 / stop.unit);       // planet radii
      const double range = Length(toPlanet);
      const float pixels = static_cast<float>(baked::Focal / range);            // radius of the planet on the screen
      // The planet: the globe with the rings.
      const Globe* planet = nullptr;
      double farthest = 1e300;
      for (int i = 0; i < view.count; ++i)
      {
        const Globe& globe = view.globes[i];
        const double distance = Length(globe.centre) * globe.scale;
        Check(distance <= farthest * (1 + 1e-5), "a near globe draws before a far globe");
        farthest = distance;
        Check(Near(Length(globe.axis), 1) && Near(Length(globe.prime), 1) && Near(Dot(globe.axis, globe.prime), 0), "the axes of a globe are not orthonormal");
        Check(globe.disc > 0 && globe.disc <= 1 && globe.scale > 0, "a globe of the frame draws no disc");
        if (globe.ringOuter > 0) planet = &globe;
      }
      if (pixels > GlobePoint)
      {
        Check(planet != nullptr, "the planet is missing at the stop of the planet");
        discs = true;
      }
      if (planet)
      {
        Check(Length(planet->centre - Narrow(toPlanet)) < 1e-4f * static_cast<float>(range) && planet->scale == 1, "the planet is not at the place of the stop");
        Check(Length(planet->axis - Narrow(stop.axis)) < 1e-5f && planet->polar == baked::PlanetPolar && planet->ringInner == baked::RingInner
              && planet->ringOuter == baked::RingOuter, "the planet does not stand on the axis of the stop");
        // The planet turns prograde: longitude zero moves by the time-lapsed day.
        if (Length(primeBefore) > 0)
        {
          const float turned = std::atan2(Dot(Cross(primeBefore, planet->prime), planet->axis), Dot(primeBefore, planet->prime));
          Check(Near(turned, static_cast<float>(2 * 3.14159265358979 * 0.25 * PlanetLapse / (PlanetDayHours * 3600)), 1e-4f), "the planet does not turn round the axis");
        }
        primeBefore = planet->prime;
        Check(Near(planet->disc, std::clamp((pixels - GlobePoint) / (GlobeDisc - GlobePoint), 0.0f, 1.0f), 0.3f) && (pixels < GlobeDisc || planet->disc == 1),
              "the disc of the planet does not follow the size on the screen");
      }
      else
        primeBefore = Vec3{};
      // The point of light that stands for a small planet: with the disc share, the light stays whole.
      const float asPoint = pointLight(frame, Narrow(Unit(toPlanet)));
      if (pixels < GlobePoint && pixels > 0.02f)
      {
        points |= asPoint > 0;
        Check(asPoint > 0 || pose.fade == 0, "a planet smaller than a pixel has no point of light");
        if (pose.flight == false || pixels > 0.2f) wholePoint += asPoint / (pixels * pixels), ++wholePoints;
      }
      // Where the disc gives way to the point, the point holds the share that the disc does not draw.
      if (planet && planet->disc > 0.2f && planet->disc < 0.8f) partPoint += asPoint / (pixels * pixels * (1 - planet->disc)), ++partPoints;
      // A moon in front of the middle of the planet may show a point there; a moon behind the planet may not.
      bool moonInFront = false;
      for (int m = 0; m < MoonCount; ++m)
      {
        const Vec3d toMoon = MoonAt(m, hour) + toPlanet;
        const bool inLine = Dot(Unit(toMoon), Unit(toPlanet)) > 0.999995;
        moonInFront |= inLine && Length(toMoon) < range;
        if (inLine && Length(toMoon) > range && planet && planet->disc == 1) Check(asPoint == 0, "the point of light of a moon shows through the planet");
      }
      if (planet && planet->disc == 1 && !moonInFront) Check(asPoint == 0, "the disc and the point of the planet both show at full light");
      // The camera: clear of the rings in the ring plane.
      const double height = -Dot(toPlanet, stop.axis), inPlane = std::sqrt(std::max(range * range - height * height, 0.0));
      Check(inPlane > baked::RingOuter + 1 || std::fabs(height) > 0.5, "the camera crosses the ring plane inside the rings");
      // Moons: on the ring plane, outside the rings, far from the camera.
      for (int m = 0; m < MoonCount; ++m)
      {
        const Vec3d place = MoonAt(m, hour);                                    // from the planet centre, planet radii
        Check(std::fabs(Dot(place, stop.axis)) < 1e-9 && std::fabs(Length(place) - Moons[m].orbit) < 1e-9 && Moons[m].orbit > baked::RingOuter + 0.5,
              "a moon leaves the ring plane or sits inside the rings");
        Check(Length(place - toPlanet * -1.0) > 25 * Moons[m].radius, "the camera grazes a moon");
        const Vec3d later = MoonAt(m, hour + 1);
        const double turned = std::atan2(Dot(Cross(place, later), stop.axis), Dot(place, later));
        Check(std::fabs(turned - 2 * 3.14159265358979 * PlanetLapse / (Moons[m].days * 86400)) < 1e-9, "a moon does not move prograde at the rate of the orbit");
        Check(std::fabs(Moons[m].days * Moons[m].days / (Moons[m].orbit * Moons[m].orbit * Moons[m].orbit) / (Moons[0].days * Moons[0].days / (Moons[0].orbit * Moons[0].orbit * Moons[0].orbit)) - 1) < 0.01,
              "a moon breaks Kepler's third law against the other moons");
      }
      for (int i = 0; i < view.count; ++i) moonDisc |= view.globes[i].ringOuter == 0;
      // The Sun: a free light toward the origin.
      const float sun = pointLight(frame, Unit(frame.eye * -1.0f));
      const Vec3d toSun = Unit(pose.eye * -1.0);
      // Behind the globe: the line to the Sun passes the planet centre closer than the polar radius.
      const double along = Dot(toPlanet, toSun), miss = Length(toPlanet - toSun * along);
      if (along > 0 && miss < baked::PlanetPolar - 0.02)
      {
        hidden = true;
        Check(sun == 0, "the Sun shines through the planet");
      }
      if ((along < 0 || miss > baked::RingOuter + 0.1) && Length(pose.eye) < 0.5 * SunFar)
      {
        shown |= pose.fade == 1;
        Check(sun > 0 || pose.fade == 0, "the Sun is missing next to the planet");
      }
      // At the stop the Sun is near: the light holds at the cap wherever the planet and the rings are out of the line.
      const bool open = (along < 0 || miss > baked::RingOuter + 0.1) && frame.fade == 1 && !pose.flight;
      if (sunBefore >= 0 && open) Check(std::fabs(sun - sunBefore) <= 0.02f * sunBefore, "the light of the Sun jumps at the planet");
      sunBefore = open ? sun : -1;
      Check(sun <= SunCap * 1.01f, "the Sun is brighter than the cap");
    }
    Check(hidden && shown, "the path at the planet never hides and never shows the Sun");
    Check(wholePoints > 0 && partPoints > 0 && Near(partPoint / partPoints / (wholePoint / wholePoints), 1, 0.05f),
          "the disc and the point of the planet do not share the light");
    Check(discs && points && moonDisc, "the planet stop never shows the planet as a disc, as a point, or a moon as a disc");
    // Behind the rings the Sun dims by the depth of the rings on the line of sight.
    {
      // A camera under the ring plane that sees the Sun through the B ring, the Cassini Division and past the rings.
      const Vec3d star = Unit(stop.place * -1.0);
      const double sine = Dot(star, stop.axis);
      const auto through = [&](double radius)
      {
        // The line from the camera to the Sun crosses the ring plane at `radius`, to the side of the planet.
        const Vec3d crossing = Cross(stop.node, stop.axis) * radius;
        return SunShare(crossing - star * 3.0);                                    // camera 3 radii back along the line
      };
      Check(sine > 0.2, "the Sun does not stand over the ring plane");
      // Mean share of the sunlight across a band of the rings.
      const auto band = [&](double from, double to)
      {
        float sum = 0;
        for (int n = 0; n < 40; ++n) sum += through(from + (to - from) * (n + 0.5) / 40);
        return sum / 40;
      };
      Check(through(3.5) == 1.0f && through(1.1) == 1.0f, "the Sun dims outside the rings");
      Check(band(1.62, 1.92) < 0.1f, "the Sun does not dim behind the B ring");
      Check(band(1.96, 2.02) > 0.5f && band(1.96, 2.02) < 0.95f, "the Sun does not show through the Cassini Division");
    }
    // Far from the Sun: the light falls with the square of the distance, fades out before SunFar, and ends there.
    int square = 0, faded = 0, gone = 0;
    for (double hour = 900; hour < 1000; hour += 0.02)
    {
      const Frame frame = AtHour(scene, hour);
      const float distance = Length(frame.eye), sun = pointLight(frame, Unit(frame.eye * -1.0f));
      if (distance > 0.3f && distance < 40)
      {
        ++square;
        Check(Near(sun * distance * distance / (SunLight * (1 + 1.6f / SunCap)), 1, 0.02f), "the light of the Sun does not fall with the square of the distance");
      }
      if (distance > 0.97f * SunFar && distance < SunFar)
      {
        ++faded;
        Check(sun < 1.5e-4f, "the Sun pops out where the catalogue stars take over");
      }
      if (distance > SunFar)
      {
        ++gone;
        Check(sun == 0, "the Sun still shows where every catalogue star is brighter");
      }
    }
    Check(square > 0 && faded > 0 && gone > 0, "the flight from the planet never shows the far Sun");
    Check(AtHour(scene, 3100).planet.count == 0 && pointLight(AtHour(scene, 3100), Unit(AtHour(scene, 3100).eye * -1.0f)) == 0, "the planet or the Sun shows at the hole");
  }

  // ---- the nebula
  {
    const Scene scene(4, deep);
    int nebulaStop = 0;
    while (StopAt(nebulaStop).object != Object::Nebula) ++nebulaStop;
    const Stop& stop = StopAt(nebulaStop);
    const double arrive = stop.keys[0].time, leave = stop.keys[stop.count - 1].time;
    const Vec3 group{baked::NebulaStar[0], baked::NebulaStar[1], baked::NebulaStar[2]};
    bool full = false, partly = false, absent = false, members = false;
    float shareBefore = -1;
    for (double hour = arrive - 150; hour < leave + 600; hour += 0.25)
    {
      const Frame frame = AtHour(scene, hour);
      const Pose pose = PoseAt(hour);
      const NebulaView& view = frame.nebula;
      const Vec3d fromCentre = (pose.eye - stop.place) * (1 / stop.unit);       // nebula radii, sky axes
      const double range = Length(fromCentre);
      Check(view.share >= 0 && view.share <= 1, "the share of the nebula is out of range");
      Check(view.share == 0 || frame.hole.radius == 0, "a frame holds the nebula and the lens of the hole");
      // The fade with the distance: full inside NebulaNear, gone beyond NebulaFar, and no jump between frames.
      Check((range > NebulaNear || view.share == 1) && (range < NebulaFar || view.share == 0), "the nebula does not fade with the distance");
      // The cloud keeps the same light per pixel at any distance: a small far cloud at full light looks brighter than
      // the view at the stop. The fade runs evenly on the log of the range, to full light at the first key.
      Check(range <= stop.keys[0].range * 1.001 || view.share < 1, "a far nebula shows at full light before the stop");
      Check(range < std::sqrt(NebulaNear * NebulaFar) || view.share <= 0.5f, "the nebula does not fade evenly on the log of the range");
      if (shareBefore >= 0) Check(std::fabs(view.share - shareBefore) < 0.05f, "the nebula pops in");
      shareBefore = view.share;
      full |= view.share == 1, partly |= view.share > 0 && view.share < 1, absent |= view.share == 0;
      if (view.share == 0) continue;
      // The frame of the cloud: x on the node line of the stop, z on the axis, right-handed.
      Check(Near(Length(view.x), 1) && Near(Length(view.y), 1) && Near(Length(view.z), 1) && Length(Cross(view.x, view.y) - view.z) < 1e-4f,
            "the frame of the cloud is not orthonormal and right-handed");
      Check(Length(view.x - Narrow(stop.node)) < 1e-5f && Length(view.z - Narrow(stop.axis)) < 1e-5f, "the cloud turns against the frame of the stop");
      const Vec3 expect{static_cast<float>(Dot(fromCentre, stop.node)), static_cast<float>(Dot(fromCentre, Cross(stop.axis, stop.node))), static_cast<float>(Dot(fromCentre, stop.axis))};
      Check(Length(view.eye - expect) < 1e-4f * static_cast<float>(1 + range), "the nebula is not at the place of the stop");
      Check(range > 1.5, "the camera flies through the gas");
      // The stars of the group: free points near the direction of the group, with the light of the distance.
      const Vec3 toGroup = Unit(view.x * (group.x - view.eye.x) + view.y * (group.y - view.eye.y) + view.z * (group.z - view.eye.z));
      int near = 0;
      for (int i = 0; i < frame.pointCount; ++i)
        near += frame.points[i].lens < 0 && Dot(frame.points[i].direction, toGroup) > std::cos(0.2f / static_cast<float>(range));
      if (view.share == 1) Check(near >= NebulaStars, "the stars of the star group are missing or not at the group");
      members |= near >= NebulaStars;
    }
    Check(full && partly && absent && members, "the stop at the nebula never shows the cloud at full light, in the fade, absent, or with the stars");
    // The key at 1650 s is the view that the design round locked: eye (-1.15, 1.75, -0.35) in the frame of the cloud.
    const Frame locked = AtHour(scene, 1650);
    Check(Length(locked.nebula.eye - Vec3{-1.15f, 1.75f, -0.35f}) < 0.03f, "the locked view of the nebula does not show at 27:30");
    Check(AtHour(scene, 3100).nebula.share == 0 && AtHour(scene, 100).nebula.share == 0, "the nebula shows at the hole or at the planet");
  }

  // ---- the red supergiant
  {
    const Scene scene(6, deep);
    int starStop = 0;
    while (StopAt(starStop).object != Object::Star) ++starStop;
    const Stop& stop = StopAt(starStop);
    Check(Length(stop.place - Vec3d{baked::SupergiantPlace[0], baked::SupergiantPlace[1], baked::SupergiantPlace[2]}) < 1e-9, "the stop of the red supergiant is not at the catalogue star");
    const double arrive = stop.keys[0].time, leave = stop.keys[stop.count - 1].time;
    bool whole = false, part = false, none = false;
    float before = -1;
    for (double hour = arrive - 40; hour < leave + 40; hour += 0.25)
    {
      const Frame frame = AtHour(scene, hour);
      const Pose pose = PoseAt(hour);
      const StarView& view = frame.star;
      const Vec3d toStar = (stop.place - pose.eye) * (1 / stop.unit);
      const double range = Length(toStar);
      const float pixels = static_cast<float>(baked::Focal / range);
      Check(Near(view.disc, std::clamp((pixels - GlobePoint) / (GlobeDisc - GlobePoint), 0.0f, 1.0f), 0.3f) && (pixels < GlobeDisc || view.disc == 1)
            && (pixels > GlobePoint || view.disc == 0), "the disc of the star does not follow the size on the screen");
      // The change from the point to the disc takes most of a second or more, also on the fast way in.
      if (before >= 0) Check(std::fabs(view.disc - before) < 0.3f, "the disc of the star pops in");
      before = view.disc;
      whole |= view.disc == 1, part |= view.disc > 0 && view.disc < 1, none |= view.disc == 0;
      Check(frame.target >= 0.045f && frame.target <= 0.05f && (view.disc < 1 || frame.target == 0.05f) && (view.disc > 0 || frame.target == 0.045f),
            "the camera does not expose for the bright star");
      if (view.disc == 0) continue;
      Check(Length(view.centre - Narrow(toStar)) < 1e-4f * static_cast<float>(range), "the disc of the star is not at the place of the stop");
      Check(range > 3, "the camera flies into the star");
      Check(frame.hole.radius == 0 && frame.planet.count == 0, "the disc of the star shows with the hole or the planet");
    }
    Check(whole && part && none, "the stop at the star never shows the whole disc, the change from the point, or the point alone");
    Check(AtHour(scene, 3100).star.disc == 0 && AtHour(scene, 100).star.disc == 0 && AtHour(scene, 3300).star.disc == 0, "the disc of the star shows at another stop");
  }

  // ---- the star cluster
  {
    const Scene scene(8, deep);
    int clusterStop = 0;
    while (StopAt(clusterStop).object != Object::Cluster) ++clusterStop;
    const Stop& stop = StopAt(clusterStop);
    Check(Length(stop.place - Vec3d{baked::ClusterCentre[0], baked::ClusterCentre[1], baked::ClusterCentre[2]}) < 1e-9, "the stop of the cluster is not at the centre of the cluster");
    const double arrive = stop.keys[0].time, leave = stop.keys[stop.count - 1].time;
    bool full = false, partly = false, absent = false;
    float shareBefore = -1;
    for (double hour = arrive - 60; hour < leave + 60; hour += 0.25)
    {
      const Frame frame = AtHour(scene, hour);
      const Pose pose = PoseAt(hour);
      const ClusterView& view = frame.cluster;
      const Vec3d fromCentre = (pose.eye - stop.place) * (1 / stop.unit);
      const double range = Length(fromCentre);
      Check((range > ClusterNear || view.share == 1) && (range < ClusterFar || view.share == 0) && view.share >= 0 && view.share <= 1, "the dust does not fade with the distance");
      // As the nebula: full light from the key where the view of the stop begins (the second key; the first is far out).
      Check(range <= stop.keys[1].range * 1.001 || view.share < 1, "far dust shows at full light before the stop");
      Check(range < std::sqrt(ClusterNear * ClusterFar) || view.share <= 0.5f, "the dust does not fade evenly on the log of the range");
      if (shareBefore >= 0) Check(std::fabs(view.share - shareBefore) < 0.1f, "the dust pops in");
      shareBefore = view.share;
      full |= view.share == 1, partly |= view.share > 0 && view.share < 1, absent |= view.share == 0;
      if (view.share == 0) continue;
      Check(Length(view.eye - Narrow(fromCentre)) < 1e-4f * static_cast<float>(1 + range), "the dust is not at the place of the stop");
      Check(frame.hole.radius == 0 && frame.nebula.share == 0 && frame.star.disc == 0, "the dust shows with another object");
      Check(view.lamps == ClusterLamps, "the dust has the wrong count of lamps");
      for (int k = 0; k < baked::ClusterBright; ++k)
      {
        const float* member = baked::ClusterStars[k];
        const Vec3 place = (Vec3{member[0], member[1], member[2]} - Narrow(stop.place)) * static_cast<float>(1 / stop.unit);
        if (k < view.lamps)
          Check(Length(view.lamp[k].place - place) < 1e-3f && view.lamp[k].power > 0 && (k == 0 || view.lamp[k].power <= view.lamp[k - 1].power),
                "a lamp of the dust is not a bright member of the cluster");
        // The glare of that member: a soft free point toward the star.
        const Vec3 toward = Unit(Vec3{member[0], member[1], member[2]} - frame.eye);
        bool glare = false;
        for (int i = 0; i < frame.pointCount; ++i) glare |= frame.points[i].lens < 0 && frame.points[i].soft > 0 && Dot(frame.points[i].direction, toward) > 0.999999f;
        Check(glare, "the glare of a bright member does not sit on the star");
      }
    }
    Check(full && partly && absent, "the stop at the cluster never shows the dust at full light, in the fade, or absent");
    for (int other = 0; other < StopCount; ++other)
    {
      const Stop& away = StopAt(other);
      if (away.object == Object::Cluster) continue;
      for (double hour = away.keys[0].time; hour <= away.keys[away.count - 1].time; hour += 1)
        Check(AtHour(scene, hour).cluster.share == 0, "the dust of the cluster shows at another stop");
    }
  }

  // ---- the galaxy view, in both styles
  for (const bool deepStyle : {true, false})
  {
    Settings styled = deep;
    styled.deep = deepStyle;
    const Scene scene(8, styled);
    const float style = deepStyle ? 1.0f : 0.35f;
    int galaxyStop = 0;
    while (StopAt(galaxyStop).object != Object::Galaxy) ++galaxyStop;
    const Stop& stop = StopAt(galaxyStop);
    // The handover by the height over the plane of the galaxy.
    float lastOpen = 1;
    for (float height = 0; height < 20000; height += 1)
    {
      const Handover at = HandoverAt(height);
      Check(at.sky >= 0 && at.sky <= 1 && at.stars >= 0 && at.stars <= 1 && at.open >= 1 && at.open <= OpenMost, "a share of the handover is out of range");
      Check(at.sky == 0 || at.open == 1, "the camera opens up while the sky map still shows");
      Check(at.stars * at.open <= 4, "the stars flare in the handover");
      Check(at.stars == 1 || at.sky < 1, "the far galaxies show while the sky map is at full light");
      Check(at.open >= lastOpen && at.open <= lastOpen * 1.02f, "the opening jumps");
      lastOpen = at.open;
    }
    Check(HandoverAt(150).sky == 1 && HandoverAt(150).stars == 1 && HandoverAt(150).open == 1, "the handover starts inside the heights of the other stops");
    Check(HandoverAt(20000).sky == 0 && HandoverAt(20000).stars == 0 && HandoverAt(20000).open == OpenMost, "the handover does not end");
    // Every other stop keeps the sky of the Sun at full light.
    for (int other = 0; other < StopCount; ++other)
    {
      const Stop& away = StopAt(other);
      if (away.object == Object::Galaxy) continue;
      for (double hour = away.keys[0].time; hour <= away.keys[away.count - 1].time; hour += 1)
      {
        const Frame frame = AtHour(scene, hour);
        Check(frame.sky == style && frame.stars == 1 && frame.galaxy.gain == 0 && frame.galaxy.far == 0 && frame.target >= 0.045f,
              "the sky of another stop loses light to the galaxy view");
      }
    }
    // The rise and the return.
    bool top = false, mixed = false;
    float before[3] = {-1, -1, -1};
    for (double hour = stop.keys[0].time - 10; hour < stop.keys[stop.count - 1].time + 10; hour += 0.25)
    {
      const Frame frame = AtHour(scene, hour);
      const Pose pose = PoseAt(hour);
      const GalaxyView& view = frame.galaxy;
      const Handover at = HandoverAt(static_cast<float>(std::fabs(Dot(pose.eye, stop.axis))));
      Check(Near(frame.sky, style * at.sky * at.open, 1e-4f) && Near(frame.stars, at.stars * at.open, 1e-3f * at.open), "the sky or the stars do not follow the handover");
      Check(Near(view.gain, style * (1 - at.sky) * at.open, 1e-3f * at.open) && Near(view.far, style * (1 - at.stars) * at.open, 1e-3f * at.open),
            "the model or the far galaxies do not follow the handover and the style");
      if (before[0] >= 0)
        Check(std::fabs(at.sky - before[0]) < 0.2f && std::fabs(at.stars - before[1]) < 0.2f && at.open < before[2] * 1.42f && at.open > before[2] / 1.42f,
              "a share of the handover jumps on the route");
      before[0] = at.sky, before[1] = at.stars, before[2] = at.open;
      Check(frame.target >= 0.03f - 1e-6f && frame.target <= 0.045f + 1e-6f && (at.sky > 0 || Near(frame.target, 0.03f, 1e-6f)) && (at.sky < 1 || Near(frame.target, 0.045f, 1e-6f)),
            "the camera does not expose for the galaxy as the design round set");
      top |= at.open == OpenMost && Near(view.far, style * OpenMost, 1e-3f * OpenMost);
      mixed |= at.sky > 0 && at.sky < 1;
      if (view.gain == 0) continue;
      Check(Near(Length(view.x), 1) && Near(Length(view.y), 1) && Near(Length(view.z), 1) && Near(Dot(view.x, view.y), 0) && Near(Dot(view.x, view.z), 0)
            && Length(Cross(view.x, view.y) - view.z) < 1e-3f, "the galactic axes are not orthonormal and right-handed");
      Check(Dot(view.x, Unit(Narrow(stop.place))) > 0.9999f && Dot(view.z, Narrow(stop.axis)) > 0.9999f, "the galactic axes do not point at the centre of the galaxy and north");
      const Vec3 eye{static_cast<float>(Dot(pose.eye, Wide(view.x)) / 1000), static_cast<float>(Dot(pose.eye, Wide(view.y)) / 1000),
                     static_cast<float>(Dot(pose.eye, Wide(view.z)) / 1000)};
      Check(Length(view.eye - eye) < 1e-4f * (1 + Length(eye)), "the model is not seen from the place of the camera");
    }
    Check(top && mixed, "the rise never shows the handover or the full opening");
  }

  // ---- the far hole
  {
    const Scene scene(11, deep);
    const Stop& stop = StopAt(HoleStop());
    const double arrive = stop.keys[0].time, mark = stop.mark;
    bool pointSeen = false, both = false, gap = false;
    float before = 0, beforeRange = 0, full = 0;
    for (double hour = arrive - 60; hour < mark; hour += 0.25)
    {
      const Frame frame = AtHour(scene, hour);
      const Pose pose = PoseAt(hour);
      if (pose.stop != HoleStop()) continue;
      // The free point of light that stands for the far disk: the last point, with a negative lens.
      float point = 0;
      for (int i = 0; i < frame.pointCount; ++i)
        if (frame.points[i].lens < 0) point += Peak(frame.points[i].light);
      if (frame.hole.radius > DiskFar && frame.hole.radius < 4 * DiskFar)
      {
        pointSeen |= point > 0;
        gap |= point <= 0;
        // Twice as near, four times the light.
        if (before > 0) Check(Near(point / before * static_cast<float>(pose.range * pose.range) / (beforeRange * beforeRange), 1, 0.02f), "the far point of light does not fall with the square of the range");
        before = point, beforeRange = static_cast<float>(pose.range);
        full = point * static_cast<float>(pose.range * pose.range);
      }
      // Where the disk takes over, the point keeps only the share that the disk does not draw.
      if (frame.hole.disk > 0.2f && frame.hole.disk < 0.8f && full > 0)
        Check(Near(point * static_cast<float>(pose.range * pose.range) / full, 1 - frame.hole.disk, 0.12f), "the far point of light and the disk both show at full light");
      if (frame.hole.radius > 0 && frame.hole.radius < DiskNear) both |= point > 0;
      Check(frame.hole.radius == 0 || frame.hole.radius > BodyFar || frame.pointCount > 0, "the story bodies are missing near the hole");
      if (frame.hole.radius > BodyFar)
        for (int i = 0; i < frame.pointCount; ++i) Check(frame.points[i].lens < 0, "a body shows to a camera far from the hole");
    }
    Check(pointSeen && !gap, "no point of light stands for the far disk");
    Check(!both, "the far point of light shows with the full disk");
  }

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
    const double stay = StopAt(HoleStop()).mark + 60;
    const Frame a = AtHour(scene, stay), b = AtHour(scene, stay + 60);
    Check(a.hole.radius > 0 && b.hole.radius > 0 && a.pointCount == 0 && b.pointCount == 0 && a.hole.spotCount == 0, "Ambient off still shows story elements in the frame");
    Check(a.hole.flow[0].turns == b.hole.flow[0].turns && a.hole.flow[0].weight == b.hole.flow[0].weight
          && a.hole.flow[1].offset == b.hole.flow[1].offset, "Ambient off still winds the gas");
    Check(std::acos(std::min(1.0f, Dot(a.hole.direction, b.hole.direction))) > 0.01f, "Ambient off stops the camera");
  }

  // ---- story bodies as point lights
  const Scene scene(5, deep);
  int bodyFrames = 0;
  for (double t = 0; t < CycleSeconds; t += 3.3)
  {
    const Frame frame = scene.At(t);
    bodyFrames += frame.pointCount > FixedBodies;
    for (int i = 0; i < frame.pointCount; ++i)
    {
      const Point& point = frame.points[i];
      // A body near the hole has a lens and the light cap of the bodies. A free light has no lens; the Sun is the brightest.
      Check(Near(Length(point.direction), 1) && (point.lens < 0 || point.lens <= 4 / static_cast<float>(frame.hole.radius) + 1e-6f)
            && std::isfinite(Peak(point.light)) && Peak(point.light) <= (point.lens < 0 ? SunCap : PointCap) && point.soft >= 0, "a body point is malformed");
    }
  }
  Check(bodyFrames > 60, "the story bodies never show on the hour");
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
    Check(PointsOf(story, DiskPlace(0, 0, BodyFar + 1), true, far) == 0, "a body shows to a camera far from the hole");
  }
  if (failures) return 1;
  std::cout << "PASS: scene model\n";
  return 0;
}
