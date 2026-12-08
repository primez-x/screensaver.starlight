#include "Scene.h"
#include "Baked.h"
#include <algorithm>
#include <random>
namespace starlight
{
namespace
{
constexpr float Pi = 3.14159265358979f;
Vec3 FromSky(float raDegrees, float decDegrees)
{
  const float ra = raDegrees * Pi / 180, dec = decDegrees * Pi / 180;
  return {std::cos(dec) * std::cos(ra), std::cos(dec) * std::sin(ra), std::sin(dec)};
}
Vec3 Turn(const Vec3& from, const Vec3& toward, float angle) { return from * std::cos(angle) + toward * std::sin(angle); }
float Smooth(float low, float high, float value)
{
  const float t = std::clamp((value - low) / (high - low), 0.0f, 1.0f);
  return t * t * (3 - 2 * t);
}
float Hash(int n, int salt)
{
  std::uint32_t h = static_cast<std::uint32_t>(n) * 0x9E3779B9u + static_cast<std::uint32_t>(salt) * 0x85EBCA6Bu;
  h ^= h >> 16, h *= 0x7FEB352Du, h ^= h >> 15, h *= 0x846CA68Bu, h ^= h >> 16;
  return (h >> 8) * (1.0f / 16777216.0f);
}
// The disk plane in the hole frame: `Nodes` and `Near` span the plane, `Normal` is the disk axis.
// The gas and every prograde body turn round `Normal`.
const float SinE = std::sin(baked::Elevation), CosE = std::cos(baked::Elevation);
const Vec3 Nodes{1, 0, 0}, Near{0, -SinE, CosE}, Normal{0, CosE, SinE};
Vec3 InDisk(float radius, float azimuth) { return (Nodes * std::cos(azimuth) + Near * std::sin(azimuth)) * radius; }

// Position on a Kepler ellipse; `turn` counts revolutions.
Vec3 OnOrbit(const Orbit& orbit, double turn)
{
  const float mean = static_cast<float>((turn + orbit.phase - std::floor(turn + orbit.phase)) * 2 * Pi);
  float anomaly = mean;
  for (int n = 0; n < 8; ++n)
    anomaly -= (anomaly - orbit.eccentricity * std::sin(anomaly) - mean) / (1 - orbit.eccentricity * std::cos(anomaly));
  const float x = orbit.axis * (std::cos(anomaly) - orbit.eccentricity);
  const float y = orbit.axis * std::sqrt(1 - orbit.eccentricity * orbit.eccentricity) * std::sin(anomaly);
  // In-plane turn by the argument, tilt out of the disk plane, then turn the node round the disk axis.
  const float ca = std::cos(orbit.argument), sa = std::sin(orbit.argument);
  const float px = x * ca - y * sa, py = x * sa + y * ca;
  const Vec3 node = InDisk(1, orbit.node), side = Cross(Normal, node);
  return node * px + (side * std::cos(orbit.tilt) + Normal * std::sin(orbit.tilt)) * py;
}
Vec3 StarAt(int star, double seconds) { return OnOrbit(Stars[star], seconds / Stars[star].period); }

// Last spiral of captured matter: from `from` inward to `endRadius`, while the path plane settles
// into the disk plane. progress 0..1; the body speeds up as the radius shrinks.
Vec3 Infall(const Vec3& from, const Vec3& axis, float endRadius, float turns, float progress)
{
  const float left = 1 - std::clamp(progress, 0.0f, 1.0f);
  const float startRadius = std::sqrt(Dot(from, from));
  const float radius = endRadius + (startRadius - endRadius) * std::pow(left, 0.6f);
  const float angle = 2 * Pi * turns * (1 - std::pow(left, 0.4f));
  const float settle = Smooth(0.15f, 0.9f, progress);
  const Vec3 pole = Unit(axis * (1 - settle) + Normal * settle);
  const Vec3 ahead = Unit(from - pole * Dot(from, pole));
  return Turn(ahead, Cross(pole, ahead), angle) * radius;
}
const Vec3 FarAway = Unit(Vec3{0.8f, 0.5f, -0.6f}) * 150;
constexpr int SingleCaptures = 13, ShowerSize = 4, Captures = SingleCaptures + 2 * ShowerSize;
constexpr float StreamSeconds = static_cast<float>(DisruptionSeconds) * 1.2f;
const Vec3 Ice{0.8f, 0.9f, 1.0f};
}

Capture CaptureAt(int event)
{
  const int k = ((event % Captures) + Captures) % Captures;
  Capture capture{};
  if (k < SingleCaptures)
    capture.start = 150 + k * (CycleSeconds / SingleCaptures);
  else
    capture.start = ((k - SingleCaptures) / ShowerSize ? 42 * 60 : 9.5 * 60) + ((k - SingleCaptures) % ShowerSize) * 1.7;
  capture.seconds = 26 + 6 * Hash(k, 1);
  capture.azimuth = 2 * Pi * (k < SingleCaptures ? Hash(k, 2) : Hash((k - SingleCaptures) / ShowerSize, 7) + 0.03f * Hash(k, 2));
  capture.tilt = (Hash(k < SingleCaptures ? k : 50 + (k - SingleCaptures) / ShowerSize, 3) - 0.5f) * 1.2f;
  capture.endRadius = 12 + 10 * Hash(k, 4);
  capture.turns = 1.1f + 0.5f * Hash(k, 5);
  return capture;
}

Story StoryAt(double seconds, const Settings& settings)
{
  Story story;
  if (!settings.ambient) return story;
  const double t = seconds - std::floor(seconds / CycleSeconds) * CycleSeconds;
  const auto add = [&story](const Vec3& position, const Vec3& light, float soft)
  {
    if (story.count < MaxBodies) story.bodies[story.count++] = {position, light, soft};
  };
  // Seconds since an event that starts at `start`, on the cycle.
  const auto since = [t](double start) { const double d = t - start; return static_cast<float>(d < 0 ? d + CycleSeconds : d); };

  // ---- Orbiting stars (S-stars) and the planet of the first star.
  story.count = FixedBodies;
  for (int star = 0; star < StarCount; ++star)
  {
    const std::array<float, 3>& c = Stars[star].colour;
    story.bodies[star] = {StarAt(star, t), Vec3{c[0], c[1], c[2]} * (settings.deep ? Stars[star].peak : 0), 0};
  }
  const float planetTurn = static_cast<float>(t / 9.0 - std::floor(t / 9.0)) * 2 * Pi;
  story.bodies[3] = {story.bodies[0].position + InDisk(2.4f, -planetTurn), Vec3{0.45f, 0.62f, 1.0f} * (settings.deep ? 1.1f : 0), 0};

  // ---- The third star is torn apart, feeds the disk, and a new star arrives later in the cycle.
  // One clock for the whole sequence, so no frame falls between two stages.
  const float torn = since(DisruptionStart), arriving = torn - static_cast<float>(ArrivalStart - DisruptionStart);
  const Vec3 tornFrom = StarAt(2, DisruptionStart);
  const Vec3 tornAxis = Unit(Cross(tornFrom, StarAt(2, DisruptionStart + 1) - tornFrom));
  const Vec3 starColour = story.bodies[2].light * (1 / Stars[2].peak);
  if (arriving < 0)
  {
    const float progress = torn / static_cast<float>(DisruptionSeconds);
    Body& star = story.bodies[2];
    star.position = torn < StreamSeconds ? Infall(tornFrom, tornAxis, 6.4f, 2.6f, std::min(progress, 0.62f)) : StarAt(2, ArrivalStart) + FarAway;
    star.light = star.light * (1 - Smooth(0.3f, 0.55f, progress));
    if (settings.deep && torn < StreamSeconds)
      for (int j = 0; j < 150; ++j)
      {
        // Debris ahead of and behind the star's centre: the tide stretches the star along the path.
        // Even spacing with a small jitter keeps the stream one ribbon instead of beads.
        const float lag = ((j + Hash(j, 11)) / 75 - 1) * 0.17f * Smooth(0.3f, 0.7f, progress);
        const float at = progress + lag;
        const float glow = Smooth(0.3f, 0.5f, progress) * std::sqrt(std::max(1 - at, 0.0f)) * (1 - Smooth(0.96f, 1.0f, at));
        const float heat = Smooth(0.5f, 0.95f, at);
        add(Infall(tornFrom, tornAxis, 6.4f, 2.6f, at), (starColour * (1 - heat) + Vec3{1, 1, 1} * heat) * (0.6f * glow), 1.3f);
      }
  }
  else if (arriving < 90)
  {
    const float u = arriving / 90;
    story.bodies[2].position = story.bodies[2].position + FarAway * ((1 - u) * (1 - u));
    story.bodies[2].light = story.bodies[2].light * Smooth(0.0f, 0.15f, u);
  }

  // ---- A gas cloud falls in and winds into the disk.
  const float cloud = since(CloudStart) / 200;
  if (settings.deep && cloud < 1.25f)
  {
    const Vec3 from = InDisk(72, 2.2f), axis = Unit(Normal * std::cos(0.45f) + Cross(from, Normal) * (std::sin(0.45f) / 72));
    const Vec3 tint{settings.accent2[0], settings.accent2[1], settings.accent2[2]};
    for (int j = 0; j < 200; ++j)
    {
      const float at = cloud + ((j + Hash(j, 21)) / 100 - 1) * (0.03f + 0.2f * Smooth(0.1f, 0.8f, cloud));
      const float glow = Smooth(0.0f, 0.06f, at) * (1 - Smooth(0.9f, 1.0f, at));
      add(Infall(from, axis, 9 + 14 * Hash(j, 22), 1.4f, at) + Normal * ((Hash(j, 23) - 0.5f) * 6 * (1 - at)),
          (tint * 0.6f + Vec3{0.4f, 0.4f, 0.4f}) * (0.016f * glow), 8.0f);
    }
  }

  // ---- Small bodies spiral in one at a time, and twice per cycle as a short swarm. Each impact
  // leaves a hot spot that orbits with the gas and fades.
  // The steady inner spot laps 153 times per cycle: the Kepler period at radius 8.487.
  const double lap = -t * 153 / CycleSeconds;
  story.spots[story.spotCount++] = {static_cast<float>(lap - std::floor(lap)), 8.487f,
                                    1.5f + 0.5f * std::sin(static_cast<float>(t * 2 * Pi * 97 / CycleSeconds)), 1.4f};
  for (int event = 0; event < Captures; ++event)
  {
    if (!settings.deep && (event >= SingleCaptures || event % 2)) continue;
    const Capture capture = CaptureAt(event);
    const float age = since(capture.start), progress = age / capture.seconds;
    const Vec3 from = InDisk(78, capture.azimuth);
    const Vec3 axis = Unit(Normal * std::cos(capture.tilt) + Cross(from, Normal) * (std::sin(capture.tilt) / 78));
    if (progress < 1.1f)
      for (int j = 0; j < 26; ++j)
      {
        const float at = progress - j * 0.0042f;
        if (at <= 0 || at >= 1) continue;
        const float trail = 1 - j / 26.0f;
        add(Infall(from, axis, capture.endRadius, capture.turns, at), Ice * ((j ? 1.1f * trail * trail : 9.0f) * Smooth(0.0f, 0.08f, at)), j ? 0.7f : 0);
      }
    const float impact = age - capture.seconds;
    if (impact >= 0 && impact < 120)
    {
      const Vec3 end = Infall(from, axis, capture.endRadius, capture.turns, 1);
      const float azimuth = std::atan2(Dot(end, Near), Dot(end, Nodes)) - impact * DiskRate * std::pow(capture.endRadius, -1.5f);
      const float turn = azimuth / (2 * Pi) + 0.5f;
      const Spot spot{turn - std::floor(turn), capture.endRadius, 5.0f * std::exp(-impact / 30) * Smooth(0.0f, 1.5f, impact), 1.8f + 0.02f * impact};
      // Keep the three strongest impacts next to the steady inner spot.
      int slot = story.spotCount < 4 ? story.spotCount++ : 1;
      if (slot == 1 && story.spotCount == 4)
        for (int n = 2; n < 4; ++n)
          if (story.spots[n].gain < story.spots[slot].gain) slot = n;
      if (slot >= story.spotCount - 1 || spot.gain > story.spots[slot].gain) story.spots[slot] = spot;
    }
  }

  // ---- The disk brightens while the cloud and the torn star feed the disk; the star's debris
  // launches one short jet burst.
  const auto flare = [](float age, float rise, float fall) { return age < 0 ? 0 : Smooth(0, rise, age) * std::exp(-std::max(age - rise, 0.0f) / fall); };
  story.activity = 1 + 0.04f * std::sin(static_cast<float>(t * 2 * Pi * 517 / CycleSeconds)) + 0.03f * std::sin(static_cast<float>(t * 2 * Pi * 211 / CycleSeconds) + 1);
  if (settings.deep)
  {
    story.activity += 0.25f * flare(since(CloudStart + 150), 60, 120) + 0.8f * flare(since(DisruptionStart + 60), 55, 150);
    const float burst = since(DisruptionStart + 125);
    story.jet = flare(burst, 5, 35) * (burst < 300 ? 1 : 0);
    story.jetFront = burst * 2.2f;
  }
  return story;
}

// The integral of a triangle wave that runs from -1 to 1 and back in two passes.
double TriangleArea(double passes)
{
  const double u = passes - 2 * std::floor(passes * 0.5);
  return u < 1 ? u * u - u : 3 * u - u * u - 2;
}

// A triangle wave averaged over TurnSeconds on each side, so each reversal is a smooth turn.
float GlideAt(const Glide& glide, float phase, double seconds)
{
  const double at = seconds / glide.seconds + phase, turn = TurnSeconds / glide.seconds;
  const double wave = (TriangleArea(at + turn) - TriangleArea(at - turn)) / (2 * turn * (1 - turn));
  return glide.centre + glide.travel * static_cast<float>(wave);
}

Scene::Scene(std::uint32_t seed, const Settings& settings) : m_settings(settings)
{
  std::mt19937 rng(seed);
  std::uniform_real_distribution<float> unit(0, 1);
  // The camera turns along a great circle that crosses the Milky Way near the galactic centre,
  // so most sessions start with the band in view and watch the band drift through.
  const Vec3 galaxyPole = FromSky(192.85948f, 27.12825f), galaxyCentre = FromSky(266.40499f, -28.93617f);
  const Vec3 across = Cross(galaxyPole, galaxyCentre);
  const Vec3 crossing = Turn(galaxyCentre, across, (unit(rng) * 2 - 1) * Pi / 3);
  const float tilt = (25 + 40 * unit(rng)) * Pi / 180 * (unit(rng) < 0.5f ? -1 : 1);
  m_pole = Unit(Turn(galaxyPole, Cross(galaxyPole, crossing), tilt));
  m_pathA = crossing;
  m_pathB = Cross(m_pole, crossing);
  m_start = (-20 + 30 * unit(rng)) * Pi / 180;
  m_pitchPhase = unit(rng) * 2 * Pi;
  for (float& phase : m_phase) phase = unit(rng) * 2;
  m_storyStart = unit(rng) * CycleSeconds;
}

Frame Scene::At(double seconds) const
{
  Frame frame{};
  const float angle = m_start + static_cast<float>(seconds * SkyRate);
  const float pitch = 0.105f * std::sin(static_cast<float>(seconds * (2 * Pi / 1373)) + m_pitchPhase);
  const Vec3 level = Turn(m_pathA, m_pathB, angle);
  frame.forward = Turn(level, m_pole, pitch);
  frame.up = Turn(m_pole, level * -1, pitch);
  frame.right = Cross(frame.forward, frame.up);
  frame.holeX = GlideAt(HoleX, m_phase[0], seconds);
  frame.holeY = GlideAt(HoleY, m_phase[1], seconds);
  frame.clockX = GlideAt(ClockX, m_phase[2], seconds);
  frame.clockY = GlideAt(ClockY, m_phase[3], seconds);
  frame.hole = Unit(frame.right * ((frame.holeX - (ScreenWidth - 1) / 2) / baked::Focal)
                    + frame.up * (((ScreenHeight - 1) / 2 - frame.holeY) / baked::Focal) + frame.forward);
  const Vec3 flatUp = Unit(frame.up - frame.hole * Dot(frame.up, frame.hole));
  const Vec3 flatRight = Cross(frame.hole, flatUp);
  frame.holeRight = Turn(flatRight, flatUp, DiskRoll);
  frame.holeUp = Turn(flatUp, flatRight * -1, DiskRoll);
  // Two flow phases wind the gas by Kepler shear, then fade out and start again at a new azimuth.
  for (int k = 0; k < 2; ++k)
  {
    const double at = m_settings.ambient ? seconds / FlowSeconds + 0.5 * k : 0.5 + 0.5 * k;
    const double cycle = std::floor(at);
    const float s = static_cast<float>(at - cycle);
    frame.flow[k].turns = (s - 0.5f) * FlowSeconds * DiskRate / (2 * Pi);
    const double offset = cycle * 0.61803398875 + 0.37 * k;
    frame.flow[k].offset = static_cast<float>(offset - std::floor(offset));
    frame.flow[k].weight = 1 - std::fabs(2 * s - 1);
  }
  const float w0 = frame.flow[0].weight, w1 = frame.flow[1].weight;
  frame.flow[0].contrast = frame.flow[1].contrast = 1 / std::sqrt(w0 * w0 + w1 * w1);
  frame.fade = static_cast<float>(std::fmin(seconds / 2.5, 1.0));

  const Story story = StoryAt(m_storyStart + seconds, m_settings);
  frame.spots = story.spots;
  frame.spotCount = story.spotCount;
  frame.activity = story.activity;
  frame.jet = story.jet;
  frame.jetFront = story.jetFront;
  const float distance = baked::Distance;
  const Vec3 camera = Vec3{0, 0, 1} * distance;
  for (int i = 0; i < story.count; ++i)
  {
    const Body& body = story.bodies[i];
    const float radius = std::sqrt(Dot(body.position, body.position));
    float seen = radius < 10 ? std::pow(std::max(1 - 2 / radius, 0.0f), 2.0f) / 0.64f : 1;   // light fades toward the horizon
    // The disk hides a body when the line of sight crosses the disk plane between camera and body.
    const float height = Dot(body.position, Normal), cameraHeight = Dot(camera, Normal);
    if (height < 0)
    {
      const Vec3 crossing = camera + (body.position - camera) * (cameraHeight / (cameraHeight - height));
      const float at = std::sqrt(Dot(crossing, crossing));
      seen *= 1 - 0.85f * Smooth(baked::DiskInner, baked::DiskInner + 1, at) * (1 - Smooth(baked::DiskOuter - 7, baked::DiskOuter - 1, at));
    }
    Point& point = frame.points[frame.pointCount++];
    point.direction = Unit(frame.hole * (distance - body.position.z) + frame.holeRight * body.position.x + frame.holeUp * body.position.y);
    const float behind = -body.position.z;
    point.lens = behind > 0 ? 4 * behind / (distance * (distance + behind)) : 0;
    point.light = body.light * seen;
    point.soft = body.soft;
  }
  return frame;
}
}
