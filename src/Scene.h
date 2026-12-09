#pragma once
// The Starlight scene as a pure function of time: the camera, the hole, the story and the clock.
// No graphics calls, so host tests can check every motion and safety rule.
#include <array>
#include <cmath>
#include <cstdint>
namespace starlight
{
struct Vec3
{
  float x = 0, y = 0, z = 0;
  Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
  Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
  Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
};
inline float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 Cross(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline Vec3 Unit(const Vec3& a) { return a * (1.0f / std::sqrt(Dot(a, a))); }

// The 1920 x 1080 layout that all screen positions use.
inline constexpr float ScreenWidth = 1920, ScreenHeight = 1080;
// Glide ranges (centre, half travel in pixels, seconds for one pass). Each axis has an own period.
// The hole periods spread the bright inner disk over the travel area inside a 10 minute session.
struct Glide { float centre, travel, seconds; };
inline constexpr Glide HoleX{1220, 360, 306}, HoleY{551, 340, 148};
inline constexpr float TurnSeconds = 6;               // a glide slows and reverses over this time on each side of a turn
inline constexpr Glide ClockX{160, 75, 396}, ClockY{470, 390, 522};
inline constexpr float FlowSeconds = 24;              // length of one disk flow phase
inline constexpr float DiskRate = 6.6f;               // disk time (masses) per second: the inner edge laps in 14 s

struct Settings
{
  bool deep = true, clock = true, ambient = true;
  std::array<float, 3> accent{0.913f, 0.540f, 0.196f}, accent2{0.913f, 0.540f, 0.196f};   // linear RGB
};
struct Flow { float turns, offset, weight, contrast; };

// ---- The story: one 60 minute cycle of matter that the hole captures. Lengths are hole masses.
// Places near the hole use the disk frame: x along the line of nodes, y along the disk axis, z in the
// disk plane (z = x cross y). The gas and every prograde body turn round the axis.
inline constexpr double CycleSeconds = 3600;
inline constexpr double CloudStart = 14 * 60, DisruptionStart = 34 * 60, DisruptionSeconds = 110, ArrivalStart = 48 * 60;
inline constexpr int MaxBodies = 1024, FixedBodies = 4, StarCount = 3;
inline constexpr float BodyCap = 80;                  // largest peak light of one body, for a camera at StoryDistance
inline constexpr float StoryDistance = 158.358931f;   // the camera distance for which the body lights are set
// Stars on Kepler ellipses round the hole. period = (2 pi / DiskRate) * axis^1.5, the same law as the
// disk gas, and every period divides the cycle. The third star is torn apart once per cycle.
struct Ellipse { float axis, eccentricity, period, tilt, node, argument, phase, peak; std::array<float, 3> colour; };
inline constexpr Ellipse Stars[StarCount] = {
  {36.712f, 0.25f, 3600.0f / 17, 1.05f, 0.6f, 0.4f, 0.10f, 60, {1.0f, 0.88f, 0.69f}},
  {43.902f, 0.35f, 3600.0f / 13, -0.85f, 2.3f, 2.0f, 0.55f, 50, {0.55f, 0.69f, 1.0f}},
  {30.915f, 0.45f, 3600.0f / 22, 0.55f, 4.1f, 5.2f, 0.80f, 42, {1.0f, 0.57f, 0.31f}},
};
struct Body { Vec3 position; Vec3 light; float soft = 0; };   // soft: extra blur radius in 1080p pixels at StoryDistance
struct Spot { float azimuth, radius, gain, size; };           // azimuth in turns; a hot clump in the disk
struct Story
{
  std::array<Body, MaxBodies> bodies;   // slots 0..2 the stars, 3 the planet, then captured matter
  int count = 0;
  std::array<Spot, 4> spots{};
  int spotCount = 0;
  float activity = 1;                   // disk brightness factor
  float jet = 0, jetFront = 0;          // burst strength 0..1 and how far the burst front has travelled
};
// A small body on the last spiral into the disk.
struct Capture { double start; float seconds, azimuth, tilt, endRadius, turns; };
Capture CaptureAt(int event);
Story StoryAt(double seconds, const Settings& settings);
// A place in the disk frame: `radius` from the axis at `azimuth` (radians from the line of nodes), `height` over the disk plane.
Vec3 DiskPlace(float radius, float azimuth, float height);

// ---- What the renderer draws.
// A point light: unit direction in sky coordinates, squared Einstein angle of the hole for that light, linear RGB peak light.
struct Point { Vec3 direction; float lens = 0; Vec3 light; float soft = 0; };
inline constexpr float PointCap = 400;                // largest peak light of one point
inline constexpr float BodyRange = 30;                // the point lens holds for a hovering camera outside this radius
// The story bodies as point lights for a camera at `camera` (disk frame). Returns the number of points.
// A camera that does not hover, or that is inside BodyRange, sees no bodies.
int PointsOf(const Story& story, const Vec3& camera, bool hovers, std::array<Point, MaxBodies>& points);
// The hole as the camera sees the hole. Directions are in sky (ICRS) coordinates.
struct HoleView
{
  Vec3 direction;                // unit direction to the hole
  Vec3 x, y, normal;             // disk frame: azimuth runs from x toward y, the gas turns round normal (y = x cross normal)
  double radius = 0;             // camera radius in hole masses; 0 when the frame holds no hole
  double speed = 0;              // radial speed of the camera against free fall from rest at infinity, outward positive.
                                 // A hovering camera has sqrt(2 / radius); see Paths.h.
  std::array<Flow, 2> flow;      // two disk flow phases that cross-fade
  std::array<Spot, 4> spots;
  int spotCount = 0;
  float activity = 1, jet = 0, jetFront = 0;
};
struct Frame
{
  Vec3 right, up, forward;       // camera axes in sky (ICRS) coordinates; right = forward cross up
  Vec3 eye;                      // camera place in parsecs, the Sun at the origin
  HoleView hole;
  std::array<Point, MaxBodies> points;   // story bodies as seen from the camera
  int pointCount = 0;
  float sky = 1, stars = 1;      // gain of the sky map and of the star field
  float fade = 1;                // scene fade-in after start
  float target = 0.045f;         // mean light of the finished frame that the camera exposes for
  float limit = 1;               // largest exposure for this frame
  float clockX = 0, clockY = 0;  // clock origin on the 1920 x 1080 layout
};
class Scene
{
public:
  Scene(std::uint32_t seed, const Settings& settings);
  Frame At(double seconds) const;
  // Where in the 60 minute story this launch begins.
  double StoryStart() const { return m_storyStart; }
private:
  Settings m_settings;
  double m_storyStart;
  std::array<float, 4> m_phase;                       // glide start phases: hole x, hole y, clock x, clock y
  float m_azimuth, m_elevationPhase, m_rollPhase;     // where on the tour round the hole this launch begins
};
// Position on a glide after `seconds`: constant speed, there and back, with a smooth turn.
float GlideAt(const Glide& glide, float phase, double seconds);

// ---- Exposure. The camera meters the finished frame and steps the exposure toward the target of the scene.
inline constexpr float ExposureCap = 64, ExposureFloor = 1.0f / 256;
inline constexpr float ExposureRate = 8;              // share of the gap to the target that closes per second
// The exposure for the next frame. `mean` is the mean light that the meter read, `seconds` the frame time.
float NextExposure(float exposure, float mean, float target, float limit, float seconds);
}
