#pragma once
// The Starlight scene as a pure function of time: camera, hole, disk state and clock position.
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
inline constexpr float DiskRoll = 0.31415927f;        // 18 degrees, right side up
inline constexpr float SkyRate = 5.2e-4f;             // camera turn in radians per second (0.03 degrees)
inline constexpr float FlowSeconds = 24;              // length of one disk flow phase
inline constexpr float DiskRate = 6.6f;               // disk time (masses) per second: the inner edge laps in 14 s

struct Settings
{
  bool deep = true, clock = true, ambient = true;
  std::array<float, 3> accent{0.913f, 0.540f, 0.196f}, accent2{0.913f, 0.540f, 0.196f};   // linear RGB
};
struct Flow { float turns, offset, weight, contrast; };

// ---- The story: one 60 minute cycle of matter that the hole captures. Lengths are hole masses.
// Positions use the hole frame: x along the disk's line of nodes (screen right), y the projected
// disk axis, z toward the camera.
inline constexpr double CycleSeconds = 3600;
inline constexpr double CloudStart = 14 * 60, DisruptionStart = 34 * 60, DisruptionSeconds = 110, ArrivalStart = 48 * 60;
inline constexpr int MaxBodies = 320, FixedBodies = 4, StarCount = 3;
inline constexpr float BodyCap = 80;                  // largest peak light of one body
// Stars on Kepler ellipses round the hole. period = (2 pi / DiskRate) * axis^1.5, the same law as the
// disk gas, and every period divides the cycle. The third star is torn apart once per cycle.
struct Orbit { float axis, eccentricity, period, tilt, node, argument, phase, peak; std::array<float, 3> colour; };
inline constexpr Orbit Stars[StarCount] = {
  {36.712f, 0.25f, 3600.0f / 17, 1.05f, 0.6f, 0.4f, 0.10f, 60, {1.0f, 0.88f, 0.69f}},
  {43.902f, 0.35f, 3600.0f / 13, -0.85f, 2.3f, 2.0f, 0.55f, 50, {0.55f, 0.69f, 1.0f}},
  {30.915f, 0.45f, 3600.0f / 22, 0.55f, 4.1f, 5.2f, 0.80f, 42, {1.0f, 0.57f, 0.31f}},
};
struct Body { Vec3 position; Vec3 light; float soft = 0; };   // soft: extra blur radius in 1080p pixels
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
struct Point { Vec3 direction; float lens = 0; Vec3 light; float soft = 0; };
struct Frame
{
  Vec3 right, up, forward;       // camera axes in sky (ICRS) coordinates
  Vec3 hole;                     // unit direction to the hole
  Vec3 holeRight, holeUp;        // the camera-facing plane through the hole; holeUp is the projected disk axis
  float holeX, holeY;            // hole centre on the 1920 x 1080 layout
  float clockX, clockY;          // clock origin on the 1920 x 1080 layout
  std::array<Flow, 2> flow;      // two disk flow phases that cross-fade
  float fade;                    // scene fade-in after start
  std::array<Point, MaxBodies> points;   // story bodies as seen from the camera
  int pointCount;
  std::array<Spot, 4> spots;
  int spotCount;
  float activity, jet, jetFront;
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
  Vec3 m_pathA, m_pathB, m_pole;
  float m_start, m_pitchPhase;
  double m_storyStart;             // where in the cycle this launch begins
  std::array<float, 4> m_phase;  // glide start phases: hole x, hole y, clock x, clock y
};
// Position on a glide after `seconds`: constant speed, there and back.
float GlideAt(const Glide& glide, float phase, double seconds);
}
