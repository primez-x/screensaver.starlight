#include "Scene.h"
#include "Baked.h"
#include "Journey.h"
#include "Paths.h"
#include <algorithm>
#include <random>
namespace starlight
{
namespace
{
constexpr float Pi = 3.14159265358979f;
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
// The disk frame: `Nodes` and `Near` span the disk plane, `Normal` is the disk axis.
const Vec3 Nodes{1, 0, 0}, Normal{0, 1, 0}, Near{0, 0, 1};
Vec3 InDisk(float radius, float azimuth) { return DiskPlace(radius, azimuth, 0); }
// The disk frame in the sky: the frame of the hole on the camera path.
struct DiskFrame { Vec3 node, normal, side; };
const DiskFrame& Disk()
{
  static const DiskFrame frame = []
  {
    int index = 0;
    while (StopAt(index).object != Object::Hole) ++index;
    const Stop& hole = StopAt(index);
    return DiskFrame{Narrow(hole.node), Narrow(hole.axis), Narrow(Cross(hole.node, hole.axis))};
  }();
  return frame;
}
Vec3 ToSky(const Vec3& place) { return Disk().node * place.x + Disk().normal * place.y + Disk().side * place.z; }
// The first stop of the path at an object of that kind.
const Stop& StopOf(Object object)
{
  int index = 0;
  while (index + 1 < StopCount && StopAt(index).object != object) ++index;
  return StopAt(index);
}

// ---- The ringed planet.
const Stop& Planet() { return StopOf(Object::Planet); }
constexpr double SunAngle = 4.855e-4;                 // angular radius of the Sun from the planet
// Light of a globe as one point: a white Lambert globe of 1 pixel radius, lit and seen from one side, has the
// light of 2 / 3 of a flat disc. The spread of a point holds 1.635 square pixels of the peak light.
constexpr float PointShare = 2.0f / 3 * Pi / 1.635f;
// Reflectance of the planet with the rings as one point, by colour: the point then holds the light of the small
// disc. Measured from the disc pass at the phase angle of the leave, 52 degrees. A moon takes the mean of the moon map.
constexpr std::array<float, 3> PlanetPoint{0.725f, 0.632f, 0.453f};
constexpr std::array<float, 3> JupiterPoint{.66f, .51f, .42f};
constexpr float MoonAlbedo = 0.52f;

// ---- The nebula. The stars of the star group in the frame of the cloud: place in nebula radii, then the light
// from 1 radius away.
constexpr float GroupStars[NebulaStars][4] = {
  {-0.0108f, -0.0668f, 0.0124f, 90}, {0.0377f, -0.1009f, 0.0534f, 50}, {0.0165f, 0.0113f, 0.0935f, 30}, {0.0987f, 0.0069f, 0.0581f, 18},
  {0.0801f, 0.0327f, 0.0371f, 12}, {0.0714f, -0.0215f, 0.1104f, 9}, {0.0207f, -0.0306f, 0.0727f, 7}};
constexpr float GroupGlow[3] = {10, 8, 6};            // soft glow round the three brightest stars, in pixels
// The star cluster. Power of a lamp of the dust per light of the star at 10 parsecs. The glare of a bright member:
// share of the light of the star, largest light of the star that counts, size in pixels.
constexpr float LampPower = 2.2e-5f, GlareShare = 0.0016f, GlareCap = 4000, GlareSoft = 7;
const Vec3 GroupColour{0.72f, 0.82f, 1.0f};           // hot blue stars

// The light of the whole disk as one point, for a far camera: peak light times the square of the radius, by the sine
// of the view angle over the disk plane. Measured from the disk pass between 1000 and 4000 hole masses.
float FarDisk(float sine)
{
  constexpr float Sine[] = {0, 0.14f, 0.5f, 1}, Light[] = {1.5e8f, 2.67e8f, 4.95e8f, 5.4e8f};
  int k = 0;
  while (k < 2 && sine > Sine[k + 1]) ++k;
  const float t = std::clamp((sine - Sine[k]) / (Sine[k + 1] - Sine[k]), 0.0f, 1.0f);
  return (Light[k] + (Light[k + 1] - Light[k]) * t) / (0.5f * Pi);      // the core of a point holds pi / 2 pixels of the peak light
}

// Position on a Kepler ellipse; `turn` counts revolutions.
Vec3 OnOrbit(const Ellipse& orbit, double turn)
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
  const float startRadius = Length(from);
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
// Points per line of matter. The points stand close enough that a camera at twice BodyRange sees one ribbon.
constexpr int Debris = 750, Trail = 125;
// Puffs of the gas cloud. The cloud is a wide ribbon: seen from over the pole of the disk the puffs must still overlap.
constexpr int Puffs = 600;

}

Vec3 DiskPlace(float radius, float azimuth, float height)
{
  return Nodes * (radius * std::cos(azimuth)) + Near * (radius * std::sin(azimuth)) + Normal * height;
}

Capture CaptureAt(int event)
{
  const int k = ((event % Captures) + Captures) % Captures;
  Capture capture{};
  if (k < SingleCaptures)
    capture.start = 150 + k * (CycleSeconds / SingleCaptures);
  else
    capture.start = ShowerStart[(k - SingleCaptures) / ShowerSize] + ((k - SingleCaptures) % ShowerSize) * 1.7;
  capture.seconds = 26 + 6 * Hash(k, 1);
  capture.azimuth = 2 * Pi * (k < SingleCaptures ? Hash(k, 2) : Hash((k - SingleCaptures) / ShowerSize, 7) + 0.03f * Hash(k, 2));
  capture.tilt = (Hash(k < SingleCaptures ? k : 50 + (k - SingleCaptures) / ShowerSize, 3) - 0.5f) * 1.2f;
  capture.endRadius = 12 + 10 * Hash(k, 4);
  capture.turns = 1.1f + 0.5f * Hash(k, 5);
  return capture;
}

Story StoryImpl(double seconds, const Settings& settings, bool withBodies)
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

  if (withBodies)
  {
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
    const float torn = since(DisruptionStart), arriving = torn - static_cast<float>(std::fmod(ArrivalStart - DisruptionStart + CycleSeconds, CycleSeconds));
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
        for (int j = 0; j < Debris; ++j)
        {
          // Debris ahead of and behind the star's centre: the tide stretches the star along the path.
          const float lag = ((j + 0.5f) / (Debris / 2) - 1) * 0.17f * Smooth(0.3f, 0.7f, progress);
          const float at = progress + lag;
          const float glow = Smooth(0.3f, 0.5f, progress) * std::sqrt(std::max(1 - at, 0.0f)) * (1 - Smooth(0.96f, 1.0f, at));
          const float heat = Smooth(0.5f, 0.95f, at);
          add(Infall(tornFrom, tornAxis, 6.4f, 2.6f, at), (starColour * (1 - heat) + Vec3{1, 1, 1} * heat) * (90.0f / Debris * glow), 1.3f);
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
      for (int j = 0; j < Puffs; ++j)
      {
        const float at = cloud + ((j + Hash(j, 21)) / (Puffs / 2) - 1) * (0.03f + 0.2f * Smooth(0.1f, 0.8f, cloud));
        const float glow = Smooth(0.0f, 0.06f, at) * (1 - Smooth(0.9f, 1.0f, at));
        // A diffuse envelope surrounds three narrower streams. Keep each parcel on the same path over time.
        const int strand = j % 5;
        const bool diffuse = strand >= 3;
        const float width = diffuse ? 8.5f + 3 * Hash(j, 24) : 3 + 2.5f * Hash(j, 24);
        const float radius = diffuse ? 9 + 14 * Hash(j, 22) : 11 + 4.5f * strand + 1.7f * Hash(j, 22);
        const float height = diffuse ? 8 * (Hash(j, 23) - .5f) : (strand - 1) * 2 + 1.2f * (Hash(j, 23) - .5f);
        const float density = diffuse ? 1.7f : 5.5f + 7 * Hash(j / 13, 25);
        add(Infall(from, axis, radius, 1.4f, at) + Normal * (height * (1 - at)),
            (tint * .75f + Vec3{.25f, .25f, .25f}) * (density / Puffs * glow), width);
      }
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
    const float impact = age - capture.seconds;
    const bool needTrail = withBodies && progress < 1.1f;
    const bool needImpact = impact >= 0 && impact < 120;
    if (!needTrail && !needImpact) continue;
    const Vec3 from = InDisk(78, capture.azimuth);
    const Vec3 axis = Unit(Normal * std::cos(capture.tilt) + Cross(from, Normal) * (std::sin(capture.tilt) / 78));
    if (needTrail)
      for (int j = 0; j <= Trail; ++j)
      {
        // The body, then a trail that covers 25 steps of 0.0042 behind the body.
        const float behind = j * (25.0f / Trail), at = progress - behind * 0.0042f;
        if (at <= 0 || at >= 1) continue;
        const float trail = 1 - behind / 26;
        add(Infall(from, axis, capture.endRadius, capture.turns, at),
            Ice * ((j ? 1.1f * trail * trail * 25 / Trail : 9.0f) * Smooth(0.0f, 0.08f, at)), j ? 0.7f : 0);
      }
    if (needImpact)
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

Story StoryAt(double seconds, const Settings& settings)
{
  return StoryImpl(seconds, settings, true);
}

Vec3d MoonAt(int moon, double hour)
{
  const Stop& planet = Planet();
  const Moon& orbit = Moons[moon];
  // Prograde: counterclockwise round the axis of the planet. Each hour starts from the same places.
  hour -= std::floor(hour / HourSeconds) * HourSeconds;
  const double turn = orbit.phase + hour * PlanetLapse / (orbit.days * 86400), angle = 2 * 3.14159265358979323846 * (turn - std::floor(turn));
  return (planet.node * std::cos(angle) + Cross(planet.axis, planet.node) * std::sin(angle)) * orbit.orbit;
}

// How close the line from `from` along `direction` passes the centre of the planet, in planet radii, with the
// polar axis stretched so that the globe is a unit sphere. `along` is the way to that closest point; a negative
// value means that the planet lies behind.
double Miss(const Stop& planet, const Vec3d& from, const Vec3d& direction, double& along)
{
  const double polar = planet.object == Object::Jupiter ? .935 : baked::PlanetPolar;
  const double stretch = 1 / polar - 1;
  const Vec3d c = from + planet.axis * (stretch * Dot(from, planet.axis)), s = Unit(direction + planet.axis * (stretch * Dot(direction, planet.axis)));
  along = -Dot(c, s);
  return Length(c + s * along);
}

float SolarVisibility(const Stop& planet, const Vec3d& camera)
{
  const Vec3d star = Unit(planet.place * -1.0);
  double share = 1, along;
  const double miss = Miss(planet, camera, star, along);
  if (along > 0)
  {
    // The limb covers the disc of the Sun over the angular radius of the Sun at the distance of the limb.
    const double width = SunAngle * Length(Planet().place) / Length(planet.place) * along;
    share = std::clamp((miss - 1 + width) / (2 * width), 0.0, 1.0);
    share = share * share * (3 - 2 * share);
  }
  if (planet.object == Object::Jupiter) return static_cast<float>(share);
  // The rings: the line to the Sun crosses the ring plane once.
  const double sine = Dot(star, planet.axis), reach = -Dot(camera, planet.axis) / sine;
  if (reach > 0)
  {
    const int count = static_cast<int>(sizeof(baked::RingDepth) / sizeof(baked::RingDepth[0]));
    const double at = (Length(camera + star * reach) - baked::RingInner) / (baked::RingOuter - baked::RingInner) * count - 0.5;
    if (at > -0.5 && at < count - 0.5)
    {
      const int low = std::clamp(static_cast<int>(std::floor(at)), 0, count - 2);
      const double depth = baked::RingDepth[low] + (baked::RingDepth[low + 1] - baked::RingDepth[low]) * std::clamp(at - low, 0.0, 1.0);
      share *= std::exp(-depth / std::fabs(sine));
    }
  }
  return static_cast<float>(share);
}

float SunShare(const Vec3d& camera) { return SolarVisibility(Planet(), camera); }

int PointsOf(const Story& story, const Vec3& camera, bool hovers, std::array<Point, MaxBodies>& points)
{
  const float distance = Length(camera);
  // The bodies fade out as the camera comes near the body range, and far out where each body is under a pixel.
  const float shown = hovers ? Smooth(BodyRange, BodyRange + 6, distance) * (1 - Smooth(BodyFar * 2 / 3, BodyFar, distance)) : 0;
  if (shown <= 0) return 0;
  const float cameraHeight = Dot(camera, Normal);
  for (int i = 0; i < story.count; ++i)
  {
    const Body& body = story.bodies[i];
    const Vec3 away = body.position - camera;
    const float far = std::max(Length(away), 1e-3f), radius = Length(body.position);
    const float fadeH = radius < 10 ? std::max(1 - 2 / radius, 0.0f) : 1.0f;
    float seen = radius < 10 ? (fadeH * fadeH) * (1.0f / 0.64f) : 1;   // light fades toward the horizon
    // The disk dims a body when the line of sight crosses the disk plane between camera and body.
    const float height = Dot(body.position, Normal);
    if (height * cameraHeight < 0)
    {
      const float at = Length(camera + away * (cameraHeight / (cameraHeight - height)));
      seen *= 1 - 0.85f * Smooth(baked::DiskInner, baked::DiskInner + 1, at) * (1 - Smooth(baked::DiskOuter - 7, baked::DiskOuter - 1, at));
    }
    // The body lights are set for a camera at StoryDistance: a closer camera sees more light and a wider blur.
    const float closer = StoryDistance / far;
    const Vec3 light = body.light * (shown * seen * closer * closer);
    const float behind = -Dot(body.position, camera) / distance;
    Point& point = points[i];
    point.direction = ToSky(away * (1 / far));
    point.lens = behind > 0 ? 4 * behind / (distance * (distance + behind)) : 0;
    point.light = {std::min(light.x, PointCap), std::min(light.y, PointCap), std::min(light.z, PointCap)};
    point.soft = body.soft * closer * 1.5f;
  }
  return story.count;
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

Handover HandoverAt(float height)
{
  const float rise = std::clamp((height - OpenLow) / (OpenHigh - OpenLow), 0.0f, 1.0f);
  return {1 - Smooth(SkyLow, SkyHigh, height), 1 - Smooth(StarsLow, StarsHigh, height), std::pow(OpenMost, rise)};
}

float NextExposure(float exposure, float mean, float target, float limit, float seconds)
{
  // The meter value is two frames old. With more than 4 / 27 of the gap per frame the exposure swings round the target.
  const float gain = std::min(ExposureRate * seconds, 0.14f);
  const float factor = std::clamp(std::pow(target / std::max(mean, 1e-6f), gain), 0.8f, 1.25f);
  return std::clamp(exposure * factor, ExposureFloor, std::min(limit, ExposureCap));
}

static void FlowAt(HoleView& hole, double hour, bool ambient)
{
  // Two flow phases wind the gas by Kepler shear, then fade out and start again at a new azimuth.
  for (int k = 0; k < 2; ++k)
  {
    const double at = ambient ? hour / FlowSeconds + 0.5 * k : 0.5 + 0.5 * k;
    const double cycle = std::floor(at);
    const float s = static_cast<float>(at - cycle);
    hole.flow[k].turns = (s - 0.5f) * FlowSeconds * DiskRate / (2 * Pi);
    const double offset = cycle * 0.61803398875 + 0.37 * k;
    hole.flow[k].offset = static_cast<float>(offset - std::floor(offset));
    hole.flow[k].weight = 1 - std::fabs(2 * s - 1);
  }
  const float w0 = hole.flow[0].weight, w1 = hole.flow[1].weight;
  hole.flow[0].contrast = hole.flow[1].contrast = 1 / std::sqrt(w0 * w0 + w1 * w1);
}

// Onsets heat small parcels of gas. Sound never changes the camera or the light paths.
void MusicResponse::Advance(const StarlightAudio& audio, float dt)
{
  const auto follow = [dt](float& value, float target, float seconds)
  {
    value += (target - value) * (1 - std::exp(-dt / seconds));
  };
  for (auto& flare : m_flares) flare.age += dt;
  for (auto& wave : m_waves) wave.age += dt;
  // Exact damped oscillation between drum hits. A new hit adds speed without jumping position.
  const float decay = std::exp(-9 * dt), c = decay * std::cos(23 * dt), s = decay * std::sin(23 * dt);
  const float push = c * m_push + s * m_velocity;
  m_velocity = c * m_velocity - s * m_push;
  m_push = push;
  follow(m_low, audio.bass * audio.bass, .055f);
  follow(m_beat, 0, .16f);
  follow(m_body, audio.loudness, .23f);
  // Spectrum already separates attacks. A second timer drops syncopation and fast kick patterns.
  if (audio.bassSerial != m_bass && audio.bassHit > 0)
  {
    m_beat = audio.bassHit;
    m_velocity = std::min(1.7f, m_velocity + 1.55f * m_beat);
    m_slot = (m_slot + 1) % m_flares.size();
    const float phase = .17f + .381966f * (m_count % 1024) + .095f * Hash(m_count, 52);
    m_flares[m_slot] = {0, 11.f + 8 * Hash(m_count, 51), phase - std::floor(phase), m_beat, m_count, {-1, -1, -1}};
    ++m_count;
  }
  m_bass = audio.bassSerial;
  // Launch a knot on the attack frame. The high band feeds the quieter jet between attacks.
  m_jetAge += dt;
  follow(m_spark, 0, .105f);
  if (audio.transientSerial != m_transient && audio.transientHit > 0)
  {
    m_jetAge = 0;
    m_spark = std::max(m_spark, audio.transientHit);
    m_wave = (m_wave + 1) % m_waves.size();
    m_waves[m_wave] = {0, audio.transientHit, audio.transientSerial};
  }
  m_transient = audio.transientSerial;
  follow(m_jet, audio.high * audio.high, .055f);
  m_intensity = audio.intensity;
}

// ---- Music over the galaxy view. Kicks light the bar and the inner arms, sharp notes the arms out to the rim.
namespace
{
constexpr float SupernovaLife = 2.2f;                                               // seconds
// The ripple of a sharp note: start radius, speed and half width in kiloparsecs and seconds.
constexpr float WaveStart = 4.5f, WaveSpeed = 26, WaveWidth = 2, WaveLife = .56f, TwinkleLife = .5f;
constexpr float TanX = ScreenWidth / (2 * baked::Focal), TanY = ScreenHeight / (2 * baked::Focal);
}

void MusicResponse::LightGalaxy(Frame& frame)
{
  GalaxyView& galaxy = frame.galaxy;
  // The lift is a share of the light of the model. A free light must follow the gain of the model: the exposure
  // rises as the camera closes, and with the Quiet sky style.
  const float share = m_intensity * std::min(1.f, galaxy.gain), free = m_intensity * std::min(1.f, galaxy.gain / OpenMost);
  // A kick must not dim the arms: the meter slows down in the settled view. The meter keeps the full rate while
  // the camera opens up or closes, where the exposure has a long way to go.
  frame.meter = 1 - .9f * Smooth(.005f, .04f, std::max({m_body, m_beat, m_spark})) * Smooth(.97f, 1, galaxy.open);
  // A place in the plane as the camera sees the place: direction, depth along the view axis, and the larger
  // screen coordinate as a share of the half screen (1 at the edge).
  struct Sight { Vec3 direction; float depth, across; };
  const auto sight = [&](const float place[2])
  {
    const Vec3 offset = Vec3{place[0], place[1], 0} - galaxy.eye;
    const Vec3 toward = galaxy.x * offset.x + galaxy.y * offset.y + galaxy.z * offset.z;
    const float depth = Dot(toward, frame.forward);
    return Sight{Unit(toward), depth, depth < .05f ? 9 : std::max(std::fabs(Dot(toward, frame.right)) / (TanX * depth),
                                                                   std::fabs(Dot(toward, frame.up)) / (TanY * depth))};
  };
  const auto emit = [&frame](const Vec3& direction, const Vec3& light, float soft)
  {
    if (std::max({light.x, light.y, light.z}) > 1e-3f && frame.pointCount < MaxBodies)
      frame.points[frame.pointCount++] = {direction, -1, light, soft};
  };

  // The light of the model: the bar swells with the bass, sustained high notes light the arms, and each sharp
  // note sends a ripple out along the arms. A close view holds little but the bar: the swell gets smaller there.
  const float bar = share * (.65f * m_beat + .2f * m_low) * (.35f + .65f * Smooth(3, 12, Length(Vec3{8, 0, 0} - galaxy.eye)));
  for (int n = 0; n + 1 < GalaxyRings; ++n)
  {
    const float r = (n + .5f) * GalaxyReach / GalaxyRings, inner = std::max(0.f, 1 - r * r / 36);
    const float arms = share * Smooth(2.2f, 4.5f, r) * (1 - Smooth(14.5f, 17.5f, r));
    float lift = bar * inner * inner * inner + arms * .2f * m_jet;
    for (const Wave& wave : m_waves)
    {
      const float d = (r - WaveStart - WaveSpeed * wave.age) / WaveWidth;
      if (wave.age < WaveLife && std::fabs(d) < 1) lift += arms * .9f * wave.strength * std::exp(-wave.age / .3f) * (1 - d * d) * (1 - d * d);
    }
    galaxy.lift[n] = std::min(lift, .8f);
  }

  // Supernovae: a kick lights one to three dense places inside the view. Each one holds the place: a flash that
  // cools from blue-white to red, hot gas round the flash, and a faint echo of light that spreads.
  for (Flare& flare : m_flares)
  {
    if (flare.age >= SupernovaLife) continue;
    if (flare.site[0] == -1)
    {
      const int count = 1 + (flare.strength > .5f) + (flare.strength > .85f);
      for (int k = 0; k < 3; ++k)
      {
        flare.site[k] = -2;
        const int first = static_cast<int>(Hash(static_cast<int>(flare.seed), 80 + k) * baked::GalaxyDense);
        for (int j = 0; k < count && j < baked::GalaxyDense && flare.site[k] < 0; ++j)
        {
          const int site = (first + 67 * j) % baked::GalaxyDense;
          if (sight(baked::GalaxyDensePlaces[site]).across < .9f && (k < 1 || site != flare.site[0]) && (k < 2 || site != flare.site[1]))
            flare.site[k] = static_cast<short>(site);
        }
      }
    }
    const float age = flare.age;
    for (int k = 0; k < 3; ++k)
    {
      if (flare.site[k] < 0) continue;
      const Sight at = sight(baked::GalaxyDensePlaces[flare.site[k]]);
      if (at.across > 1.06f) continue;
      const float size = (k == 0 ? 1 : .45f + .3f * Hash(static_cast<int>(flare.seed), 90 + k)) * (.55f + .6f * flare.strength);
      const float gain = free * size * size * std::min(1.f, .6f + 13 * age) * (1 - Smooth(1.5f, SupernovaLife, age));
      const float scale = size * baked::Focal / at.depth;                           // pixels per kiloparsec at the place
      const Vec3 tint = Vec3{.62f, .78f, 1} + Vec3{.38f, -.28f, -.8f} * Smooth(.03f, 1, age);
      emit(at.direction, Vec3{.86f, .92f, 1} * (150 * gain * (std::exp(-age / .11f) + .1f * std::exp(-age / .6f))), .9f);
      emit(at.direction, tint * (7 * gain * std::exp(-age / .5f)),
           std::clamp(.06f * scale * (1 + 2.2f * (1 - std::exp(-1.8f * age))), 1.6f, 26.f));
      emit(at.direction, tint * (.9f * gain * std::exp(-age / .8f)),
           std::clamp(.17f * scale * (1 + 2 * (1 - std::exp(-1.3f * age))), 5.f, 52.f));
    }
  }

  // Twinkles: the front of each ripple lights a share of the arm places inside the view.
  if (std::none_of(m_waves.begin(), m_waves.end(), [](const Wave& wave) { return wave.age < WaveLife + TwinkleLife; })) return;
  std::array<Sight, baked::GalaxyArms> sights;
  int seen = 0;
  for (int n = 0; n < baked::GalaxyArms; ++n) seen += (sights[n] = sight(baked::GalaxyArmPlaces[n])).across < 1;
  const float chance = std::min(.5f, 64.f / std::max(seen, 1));
  for (int n = 0; n < baked::GalaxyArms; ++n)
  {
    if (sights[n].across >= 1) continue;
    const float delay = (std::hypot(baked::GalaxyArmPlaces[n][0] - 8, baked::GalaxyArmPlaces[n][1]) - WaveStart) / WaveSpeed;
    float light = 0;
    for (const Wave& wave : m_waves)
    {
      const float age = wave.age - delay - .06f * Hash(n, 97);
      if (age >= 0 && age < TwinkleLife && Hash(n, static_cast<int>(wave.seed)) < chance * (.35f + .65f * wave.strength))
        light += wave.strength * (.3f + .7f * Hash(n, 98)) * std::exp(-age / .14f) * (1 - Smooth(.3f, TwinkleLife, age));
    }
    emit(sights[n].direction, (Hash(n, 99) < .8f ? Vec3{.6f, .78f, 1} : Vec3{1, .86f, .74f}) * (60 * free * light), .8f);
  }
}

void MusicResponse::Apply(Frame& frame)
{
  if (frame.fade <= 0) return;
  const float lift = m_intensity * (.07f * m_body + .09f * m_beat);
  frame.planet.starLight *= 1 + lift;
  frame.nebula.share *= 1 + lift;
  frame.cluster.share *= 1 + lift;
  HoleView& hole = frame.hole;
  // Hand the beat to the gas as the disk fills the view. The music orbit uses gas alone.
  const float field = m_intensity * (hole.radius == 0 ? 1 : Smooth(145, 430, static_cast<float>(hole.radius)));
  // The nuclear field has many more bright stars per degree. Keep the kick travel at full scale there.
  const float light = field * (1 - .55f * frame.nucleus);
  frame.pulse = {(m_beat + .24f * m_low) * light, (m_spark + .42f * m_jet) * light, m_push * field};
  if (frame.galaxy.gain > 0) LightGalaxy(frame);
  if (hole.radius == 0 || hole.disk <= 0) return;
  const float strength = m_intensity * hole.disk;
  // Only the slow envelope changes total disk activity. Fast events heat individual filaments.
  hole.activity += .08f * strength * m_body;
  for (unsigned n = 0; n < m_flares.size() && hole.spotCount < 4; ++n)
  {
    const Flare& flare = m_flares[(m_slot + m_flares.size() - n) % m_flares.size()];
    if (flare.age >= .8f) continue;
    const float phase = flare.phase - flare.age * DiskRate * std::pow(flare.radius, -1.5f) / (2 * Pi);
    const float gain = (1 - Smooth(.44f, .8f, flare.age)) * std::exp(-flare.age / .21f) *
                       8.f * flare.strength * strength;
    hole.spots[hole.spotCount++] = {phase - std::floor(phase), flare.radius, gain, 1.65f, 4.f + 6.f * flare.age};
  }
  const float jet = strength * (6.5f * m_spark + 1.3f * m_jet + .35f * m_beat) *
                    Smooth(BodyRange, BodyRange + 6, static_cast<float>(hole.radius));
  if (jet > .004f && jet > hole.jet)
  {
    hole.jet = jet;
    hole.jetFront = 30 + 42 * std::min(m_jetAge, 1.f);
  }
}

// A continuous music orbit never enters the disk, the fall or the black seam.
Frame Scene::Orbit(double seconds) const
{
  Frame frame{};
  const double time = seconds + m_start;
  constexpr double rate = .027, tiltRate = .05, latitude = .4, swing = .25;
  const double azimuth = std::remainder(time * rate, 2 * Pi);
  const double elevation = std::asin(latitude + swing * std::sin(time * tiltRate));
  const Vec3 across = Turn(Disk().node, Disk().side, static_cast<float>(azimuth));
  const Vec3 away = Turn(across, Disk().normal, static_cast<float>(elevation));
  HoleView& hole = frame.hole;
  hole.radius = 102 + 34 * std::cos(time * .035);
  hole.direction = away * -1;
  hole.speed = Falling(hole.radius, 0).w;
  hole.x = Disk().node, hole.y = Disk().side, hole.normal = Disk().normal;
  FlowAt(hole, time, true);
  frame.nucleus = 1;
  frame.nuclearEye = away * static_cast<float>(hole.radius * MassParsec);
  frame.eye = Narrow(StopOf(Object::Hole).place) + frame.nuclearEye;
  // Parallel transport keeps the camera from rolling against the stars as the disk tilts.
  // Integrate sin(elevation) over azimuth in the left-handed disk frame.
  const Vec3 level = Unit(Cross(hole.direction, hole.normal));
  const double bank = rate * (latitude * seconds - swing / tiltRate * std::cos(time * tiltRate));
  const Vec3 right = Turn(level, Cross(level, hole.direction), static_cast<float>(std::remainder(bank, 2 * Pi)));
  const Vec3 up = Cross(right, hole.direction);
  // Keep the shadow near the centre and spread the bright arcs across the panel.
  const float dx = (GlideAt(HoleX, m_phase[0], seconds) - HoleX.centre) * .21f / baked::Focal;
  const float dy = (GlideAt(HoleY, m_phase[1], seconds) - HoleY.centre) * .245f / baked::Focal;
  frame.forward = Unit(hole.direction - right * dx + up * dy);
  frame.right = Unit(Cross(frame.forward, up));
  frame.up = Cross(frame.right, frame.forward);
  // A fixed exposure preserves bass pulses without pumping the stellar background.
  hole.activity = .65f;
  frame.limit = .65f;
  frame.fixedExposure = true;
  return frame;
}

Scene::Scene(std::uint32_t seed, const Settings& settings) : m_settings(settings)
{
  std::mt19937 rng(seed);
  std::uniform_real_distribution<float> unit(0, 1);
  for (float& phase : m_phase) phase = unit(rng) * 2;
  m_start = unit(rng) * LaunchEnd;
}

Frame Scene::At(double seconds) const
{
  Frame frame{};
  const double hour = m_start + seconds;
  const Pose pose = PoseAt(hour);
  frame.eye = Narrow(pose.eye);
  frame.clockFade = static_cast<float>(std::fmin(seconds / 2.5, 1.0));
  frame.fade = frame.clockFade * static_cast<float>(pose.fade);
  // The camera path puts the look target on the view axis. One more turn brings the target to the glide place:
  // the smallest turn that takes the screen direction of that place onto the view axis. Where the view holds
  // the path, the glide place gives way to the middle of the screen.
  const Vec3 right = Narrow(pose.right), up = Narrow(pose.up), ahead = Narrow(pose.forward);
  // Track the vanishing point while the disk resolves. Return to the full glide on the slow orbit.
  if (StopAt(pose.stop).object == Object::Hole && pose.range < HoleFar)
  {
    const float radius = static_cast<float>(pose.range);
    frame.approach = Smooth(195, 430, radius) *
                     (1 - Smooth(std::log(90000.f), std::log(static_cast<float>(HoleFar)), std::log(radius)));
  }
  const float glide = (1 - static_cast<float>(pose.steady)) * (1 - .78f * frame.approach);
  const Vec3 toward = Unit(Vec3{glide * (GlideAt(HoleX, m_phase[0], seconds) - (ScreenWidth - 1) / 2) / baked::Focal,
                                glide * ((ScreenHeight - 1) / 2 - GlideAt(HoleY, m_phase[1], seconds)) / baked::Focal, 1});
  const Vec3 axis{toward.y, -toward.x, 0};
  const auto turned = [&](const Vec3& a)
  {
    const Vec3 once = Cross(axis, a), b = a + once + Cross(axis, once) * (1 / (1 + toward.z));
    return right * b.x + up * b.y + ahead * b.z;
  };
  frame.right = turned({1, 0, 0}), frame.up = turned({0, 1, 0}), frame.forward = turned({0, 0, 1});
  frame.clockX = GlideAt(ClockX, m_phase[2], seconds);
  frame.clockY = GlideAt(ClockY, m_phase[3], seconds);
  // High over the plane of the galaxy the camera leaves the layer of the stars: the model of the galaxy and the far
  // galaxies take over, and the camera opens up. The camera then exposes for the galaxy as the design round set.
  const Stop& galaxy = StopOf(Object::Galaxy);
  const Handover handover = HandoverAt(static_cast<float>(std::fabs(Dot(pose.eye, galaxy.axis))));
  const float style = m_settings.deep ? 1.0f : 0.35f;
  // Exchange both sky sources above the plane, while the resolved fields have zero gain.
  const Vec3d offset = pose.eye - galaxy.place;
  const float distance = static_cast<float>(Length(offset));
  if (distance < 6200)
  {
    frame.nucleus = .2f * (1 - Smooth(3500, 6200, distance)) + .8f * (1 - Smooth(-2, std::log(3500.f), std::log(std::max(distance, .01f))));
    frame.nuclearEye = StopAt(pose.stop).object == Object::Hole ? Narrow(pose.away * (pose.range * MassParsec)) : Narrow(offset);
  }
  frame.sky = style * handover.sky * handover.open;
  frame.stars = handover.stars * handover.open;
  frame.target = 0.045f - 0.015f * (1 - handover.sky);
  if (pose.fade <= 0) return frame;                       // the black seam of the hour holds no object
  if (handover.sky < 1 || handover.stars < 1)
  {
    GalaxyView& view = frame.galaxy;
    const Vec3d x = galaxy.node * -1.0, z = galaxy.axis, y = Cross(z, x);
    view.x = Narrow(x), view.y = Narrow(y), view.z = Narrow(z);
    view.eye = Narrow(Vec3d{Dot(pose.eye, x), Dot(pose.eye, y), Dot(pose.eye, z)} * 1e-3);
    // The style dims the glow of the Milky Way against the stars. The far galaxies follow the model: the galaxy
    // from outside then looks the same in both styles.
    view.gain = style * (1 - handover.sky) * handover.open;
    view.open = std::log(handover.open) / std::log(OpenMost);
    view.far = style * (1 - handover.stars) * handover.open;
  }
  const auto free = [&frame](const Vec3& direction, const Vec3& light, float soft)
  {
    if (frame.pointCount < MaxBodies) frame.points[frame.pointCount++] = {direction, -1, light, soft};
  };

  // ---- The Sun: a point of light at the origin, with a soft glow.
  const Stop& focus = StopAt(pose.stop);
  const bool jupiter = focus.object == Object::Jupiter, proxima = focus.object == Object::Proxima;
  const double sunRange = Length(pose.eye);
  if (sunRange < SunFar)
  {
    const float range = static_cast<float>(sunRange);
    const float light = std::min(SunLight / std::max(range * range, 1e-12f), SunCap) * (1 - Smooth(0.7f * SunFar, SunFar, range))
                        * (jupiter ? SolarVisibility(focus, pose.away * pose.range)
                                   : SunShare((pose.eye - Planet().place) * (1 / Planet().unit)));
    if (light > 0)
    {
      const Vec3 toward = Narrow(Unit(pose.eye * -1.0)), colour{SunColour[0], SunColour[1], SunColour[2]};
      free(toward, colour * light, 0);
      free(toward, colour * (light * (1.6f / SunCap)), 14);
    }
  }

  // A planet below the disc threshold still reflects light, even while the camera visits a neighbour.
  const auto reflection = [&](const Vec3d& away, const Vec3d& star, const std::array<float, 3>& albedo,
                              const std::array<float, 3>& colour, float area)
  {
    const double cosine = std::clamp(-Dot(Unit(away), star), -1.0, 1.0), angle = std::acos(cosine);
    const float phase = static_cast<float>((std::sin(angle) + (Pi - angle) * cosine) / Pi);
    const float light = std::clamp(PointShare * phase * area, 0.f, PointCap);
    free(Narrow(Unit(away)), Vec3{colour[0] * albedo[0], colour[1] * albedo[1], colour[2] * albedo[2]} * light, 0);
  };
  if (jupiter || focus.object == Object::Planet)
  {
    const Stop& other = jupiter ? Planet() : StopOf(Object::Jupiter);
    const Vec3d away = other.place - pose.eye;
    const float pixels = static_cast<float>(baked::Focal * other.unit / Length(away));
    if (pixels > .02f)
      reflection(away, Unit(other.place * -1.0), jupiter ? PlanetPoint : JupiterPoint, SunColour, pixels * pixels);
  }
  // Proxima Centauri lies below the catalogue limit. Model the orbit at 0.0485 AU and the red dwarf at 0.154 solar radii.
  const Stop& world = StopOf(Object::Proxima);
  const Vec3d dwarf = world.place + world.node * 2.35e-7 - pose.eye;
  const double dwarfDistance = Length(dwarf);
  if (dwarfDistance < 6)
  {
    const float light = static_cast<float>(std::min(120.0, .009 / (dwarfDistance * dwarfDistance))) *
                        (1 - Smooth(4, 6, static_cast<float>(dwarfDistance)));
    const float size = static_cast<float>(baked::Focal * 3.47e-9 / dwarfDistance);
    free(Narrow(Unit(dwarf)), Vec3{1, .42f, .19f} * light, size * .36f);
  }

  // ---- Nearby worlds share the same disc, phase, point and moon occlusion model.
  if (focus.object == Object::Planet || jupiter || proxima)
  {
    const Stop& planet = focus;
    PlanetView& view = frame.planet;
    const Vec3d star = proxima ? planet.node : Unit(planet.place * -1.0);
    const Vec3d fromPlanet = pose.away * pose.range;
    view.surface = jupiter ? Surface::Jupiter : proxima ? Surface::Proxima : Surface::Saturn;
    if (proxima) view.colour = {1, .55f, .31f};
    view.star = Narrow(star);
    // The planet turns prograde round the axis. Each hour starts from the same face.
    const double sinceSeam = hour - std::floor(hour / HourSeconds) * HourSeconds;
    const double day = proxima ? 0 : sinceSeam * PlanetLapse / ((jupiter ? 9.925 : PlanetDayHours) * 3600), spin = 2 * 3.14159265358979323846 * (day - std::floor(day));
    const Vec3d prime = planet.node * std::cos(spin) + Cross(planet.axis, planet.node) * std::sin(spin);
    struct Body { Globe globe; double distance; };
    std::array<Body, MaxGlobes> bodies;
    int count = 0;
    const auto add = [&](const Vec3d& place, double radius, const Globe& look, const std::array<float, 3>& albedo)
    {
      // `place` is the centre from the centre of the planet, in planet radii.
      const Vec3d away = place - fromPlanet;
      const double distance = Length(away);
      const float pixels = static_cast<float>(baked::Focal * radius / distance);
      Globe globe = look;
      globe.centre = Narrow(away * (1 / radius));
      globe.scale = static_cast<float>(radius);
      globe.disc = Smooth(GlobePoint, GlobeDisc, pixels);
      if (globe.disc > 0 && count < MaxGlobes)
      {
        // Far globes first: a near globe then covers a far globe.
        int slot = count++;
        for (; slot > 0 && bodies[slot - 1].distance < distance; --slot) bodies[slot] = bodies[slot - 1];
        bodies[slot] = {globe, distance};
      }
      // A globe behind the planet shows no point of light.
      double along;
      const bool behind = radius < 1 && Miss(planet, fromPlanet, away, along) < 1 && along > 0 && Dot(away, fromPlanet * -1.0) > Dot(fromPlanet, fromPlanet);
      if (globe.disc < 1 && pixels > 0.02f && !behind)
      {
        // The share that the disc does not draw: one point with the light of the lit part of the globe.
        reflection(away, star, albedo, view.colour, view.starLight * pixels * pixels * (1 - globe.disc));
      }
    };
    Globe globe;
    globe.axis = Narrow(planet.axis), globe.prime = Narrow(prime);
    globe.haze = proxima ? .22f : .12f;
    if (jupiter) globe.polar = .935f;
    else if (!proxima) globe.polar = baked::PlanetPolar, globe.ringInner = baked::RingInner, globe.ringOuter = baked::RingOuter;
    add(Vec3d{}, 1, globe, jupiter ? JupiterPoint :
        proxima ? std::array<float, 3>{.39f, .34f, .31f} : PlanetPoint);
    if (jupiter)
    {
      // Io orbits at 421,700 km in 1.769 Earth days.
      const double angle = 2 * Pi * (sinceSeam * PlanetLapse / (1.769 * 86400) + .35);
      const Vec3d place = (planet.node * std::cos(angle) + Cross(planet.axis, planet.node) * std::sin(angle)) * 5.899;
      Globe io;
      io.axis = Narrow(planet.axis), io.prime = Narrow(Unit(place * -1.0));
      io.tint = {1, .76f, .35f}, io.moon = true;
      add(place, .02548, io, {.61f, .46f, .22f});
    }
    if (focus.object == Object::Planet) for (int m = 0; m < MoonCount; ++m)
    {
      // A moon keeps one face to the planet.
      const Vec3d place = MoonAt(m, hour);
      Globe moon;
      moon.axis = Narrow(planet.axis), moon.prime = Narrow(Unit(place * -1.0));
      moon.tint = Moons[m].tint, moon.haze = Moons[m].haze, moon.moon = true;
      add(place, Moons[m].radius, moon, {MoonAlbedo * moon.tint[0], MoonAlbedo * moon.tint[1], MoonAlbedo * moon.tint[2]});
    }
    for (int i = 0; i < count; ++i) view.globes[i] = bodies[i].globe;
    view.count = count;
  }
  // ---- The nebula and the stars of the star group, wherever the camera is near enough.
  {
    const Stop& nebula = StopOf(Object::Nebula);
    const Vec3d fromCentre = (pose.eye - nebula.place) * (1 / nebula.unit), across = Cross(nebula.axis, nebula.node);
    const float share = 1 - Smooth(std::log(NebulaNear), std::log(NebulaFar), std::log(static_cast<float>(Length(fromCentre))));
    if (share > 0)
    {
      NebulaView& view = frame.nebula;
      view.x = Narrow(nebula.node), view.y = Narrow(across), view.z = Narrow(nebula.axis);
      view.eye = {static_cast<float>(Dot(fromCentre, nebula.node)), static_cast<float>(Dot(fromCentre, across)), static_cast<float>(Dot(fromCentre, nebula.axis))};
      view.share = share;
      for (int n = 0; n < NebulaStars; ++n)
      {
        const Vec3 away = view.x * (GroupStars[n][0] - view.eye.x) + view.y * (GroupStars[n][1] - view.eye.y) + view.z * (GroupStars[n][2] - view.eye.z);
        const float light = std::min(GroupStars[n][3] / Dot(away, away), PointCap) * share;
        free(Unit(away), GroupColour * light, 0);
        if (n < 3) free(Unit(away), GroupColour * (0.004f * light), GroupGlow[n]);
      }
    }
  }

  // ---- The red supergiant. The disc takes over from the point of the star field, and the camera exposes for the
  // bright disc as the design round set.
  {
    const Stop& star = StopOf(Object::Star);
    const Vec3d toStar = (star.place - pose.eye) * (1 / star.unit);
    const float disc = Smooth(GlobePoint, GlobeDisc, static_cast<float>(baked::Focal / Length(toStar)));
    if (disc > 0)
    {
      frame.star.centre = Narrow(toStar);
      frame.star.disc = disc;
      // The cells drift slowly, and start each hour from the same pattern.
      frame.star.drift = static_cast<float>((hour - std::floor(hour / HourSeconds) * HourSeconds) * 0.004);
      frame.target = 0.045f + 0.005f * disc;
    }
  }

  // ---- The dust of the star cluster, lit by the brightest members, and the glare of those members.
  {
    const Stop& cluster = StopOf(Object::Cluster);
    const Vec3d fromCentre = (pose.eye - cluster.place) * (1 / cluster.unit);
    const float share = 1 - Smooth(std::log(ClusterNear), std::log(ClusterFar), std::log(static_cast<float>(Length(fromCentre))));
    if (share > 0)
    {
      ClusterView& view = frame.cluster;
      view.eye = Narrow(fromCentre);
      view.share = share;
      view.lamps = ClusterLamps;
      for (int k = 0; k < baked::ClusterBright; ++k)
      {
        const float* member = baked::ClusterStars[k];
        const Vec3 place{member[0], member[1], member[2]};
        if (k < ClusterLamps) view.lamp[k] = {(place - Narrow(cluster.place)) * static_cast<float>(1 / cluster.unit), member[3] * LampPower};
        // A soft glow round the star, by the light that reaches the camera.
        const Vec3 away = place - frame.eye;
        const float light = std::min(member[3] * 100 / Dot(away, away), GlareCap) * GlareShare * share;
        free(Unit(away), Vec3{member[4], member[5], member[6]} * light, GlareSoft);
      }
    }
  }

  // No hole far from the hole or at another object.
  if (StopAt(pose.stop).object != Object::Hole || pose.range >= HoleFar) return frame;

  // ---- The hole. On the path the lens treats the camera as a camera that hovers; in the fall the camera has the
  // speed of the fall.
  HoleView& hole = frame.hole;
  hole.radius = pose.range;
  hole.speed = Falling(pose.range, pose.release).w;
  hole.direction = Narrow(pose.away) * -1;
  hole.x = Disk().node, hole.y = Disk().side, hole.normal = Disk().normal;
  const float radius = static_cast<float>(pose.range);
  hole.disk = 1 - Smooth(std::log(DiskNear), std::log(DiskFar), std::log(radius));
  FlowAt(hole, hour, m_settings.ambient);
  if (hole.disk > 0)
  {
    const bool needBodies = pose.release == 0 && radius > BodyRange && radius < BodyFar;
    const Story story = StoryImpl(hour, m_settings, needBodies);
    hole.spots = story.spots;
    hole.spotCount = story.spotCount;
    hole.activity = story.activity;
    // The jet burst draws along straight view rays, as the bodies do: the burst fades where the camera comes near.
    hole.jet = story.jet * Smooth(BodyRange, BodyRange + 6, radius);
    hole.jetFront = story.jetFront;
    if (needBodies)
    {
      const Vec3 away = Narrow(pose.away);
      frame.pointCount = PointsOf(story, Vec3{Dot(away, Disk().node), Dot(away, Disk().normal), Dot(away, Disk().side)} * radius, true,
                                  frame.points);
    }
  }
  if (hole.disk < 1)
  {
    // Far away the disk is one point of light in the colour of the disk.
    const float light = FarDisk(std::fabs(Dot(hole.direction, hole.normal))) * hole.activity * (1 - hole.disk) / (radius * radius);
    Point& point = frame.points[frame.pointCount++];
    point.direction = hole.direction;
    point.lens = -1;
    point.light = Vec3{m_settings.accent[0], m_settings.accent[1], m_settings.accent[2]} * std::min(light, PointCap);
  }
  return frame;
}
}
