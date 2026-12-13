#pragma once
// The Starlight scene as a pure function of time: what the camera of the journey sees, the story at the hole,
// the exposure and the clock. Journey.h holds the camera path. No graphics calls, so host tests can check every rule.
#include "Vector.h"
#include "Music.h"
#include <array>
#include <cmath>
#include <cstdint>
namespace starlight
{
// The 1920 x 1080 layout that all screen positions use.
inline constexpr float ScreenWidth = 1920, ScreenHeight = 1080;
// Glide ranges (centre, half travel in pixels, seconds for one pass). Each axis has an own period.
// The sight that the camera looks at roams over most of the screen: the travel area of `HoleX` and `HoleY`, with
// passes of about one minute. A bright sight can be as large as a third of the screen. With a slow drift over a
// smaller area such a sight kept the same pixels lit: 14% to 22% wear of the most loaded pixel in 10 minutes,
// against 7% to 10% with the roam (the figure depends on where the roam stands when the bright stops come).
// On the left the sight passes under the clock.
struct Glide { float centre, travel, seconds; };
inline constexpr Glide HoleX{960, 700, 61}, HoleY{540, 380, 43};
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
// All captures now take place during one uninterrupted visit to Sagittarius A*.
inline constexpr double CycleSeconds = 3600;
inline constexpr double ShowerStart[2] = {2925, 2966};
inline constexpr double CloudStart = 3008, ArrivalStart = 3110, DisruptionStart = 3260, DisruptionSeconds = 110;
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
struct Spot { float azimuth, radius, gain, size, stretch = 1; };  // azimuth in turns, radial size, tangential stretch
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
// A point light: unit direction in sky coordinates, squared Einstein angle of the hole for that light, linear RGB peak
// light. A negative lens marks a free light that the hole does not bend.
struct Point { Vec3 direction; float lens = 0; Vec3 light; float soft = 0; };
inline constexpr float PointCap = 400;                // largest peak light of one point
inline constexpr float BodyRange = 30;                // the point lens holds for a hovering camera outside this radius
inline constexpr float BodyFar = 3000;                // from this radius each body is far under a pixel and too faint to show
// The story bodies as point lights for a camera at `camera` (disk frame). Returns the number of points.
// A camera that does not hover, that is inside BodyRange or that is beyond BodyFar sees no bodies.
int PointsOf(const Story& story, const Vec3& camera, bool hovers, std::array<Point, MaxBodies>& points);
// The hole as the camera sees the hole. Directions are in sky (ICRS) coordinates.
struct HoleView
{
  Vec3 direction;                // unit direction to the hole
  Vec3 x, y, normal;             // disk frame: azimuth runs from x toward y, the gas turns round normal (y = x cross normal)
  double radius = 0;             // camera radius in hole masses; 0 when the frame holds no hole
  double speed = 0;              // radial speed of the camera against free fall from rest at infinity, outward positive.
                                 // A hovering camera has sqrt(2 / radius), a camera in free fall has 0; see Paths.h.
  std::array<Flow, 2> flow;      // two disk flow phases that cross-fade
  std::array<Spot, 4> spots;
  int spotCount = 0;
  float activity = 1, jet = 0, jetFront = 0;
  float disk = 1;                // share of the disk light that draws as a disk; the rest is one point of light
};
// Far from the hole. The disk is under one pixel from about 5e4 hole masses: between DiskNear and DiskFar the disk
// gives way to one point of light. The lens ring of a far star is under one pixel from HoleFar: beyond that
// radius the frame holds no hole.
inline constexpr float DiskNear = 1.5e4f, DiskFar = 6e4f;
inline constexpr double HoleFar = 1.2e7;
// ---- The ringed planet: Saturn, with four of the large moons, and the Sun as the star of the planet.
// The planet and the moons turn at a film speed of their own: PlanetLapse times real time. With that speed the
// planet turns once in 8 minutes.
inline constexpr double PlanetLapse = 80, PlanetDayHours = 10.656;
struct Moon
{
  double orbit, radius;          // radius of the orbit and of the moon, in planet radii
  double days;                   // period of the orbit
  double phase;                  // place on the orbit at the start of the hour, in turns from the node line of the planet
  std::array<float, 3> tint;     // colour of the surface
  float haze;
};
inline constexpr int MoonCount = 4;
inline constexpr Moon Moons[MoonCount] = {
  {4.89, 0.0088, 1.888, 0.21, {0.92f, 0.92f, 0.92f}, 0},          // Tethys
  {6.26, 0.0093, 2.737, 0.62, {0.90f, 0.90f, 0.90f}, 0},          // Dione
  {8.75, 0.0127, 4.518, 0.86, {0.88f, 0.87f, 0.86f}, 0},          // Rhea
  {20.27, 0.0427, 15.945, 0.34, {0.80f, 0.58f, 0.30f}, 0.3f},     // Titan, under orange haze
};
// The place of a moon from the centre of the planet, in planet radii (sky axes), at a time of the hour.
Vec3d MoonAt(int moon, double hour);
// A globe that the renderer draws with the planet shader: the planet or a moon. Lengths are radii of that globe.
struct Globe
{
  Vec3 centre;                   // from the camera to the centre of the globe
  Vec3 axis, prime;              // rotation axis and the direction of longitude zero (unit, at right angles)
  float scale = 1;               // radius of this globe in planet radii
  float polar = 1;               // polar radius
  float ringInner = 0, ringOuter = 0;   // rings from and to; 0 for a globe without rings
  float haze = 0;
  std::array<float, 3> tint{1, 1, 1};
  bool moon = false;             // the surface map: the moon map or the planet map
  float disc = 1;                // share of the light that draws as a disc; the rest is one point of light
};
inline constexpr int MaxGlobes = MoonCount + 1;
// Radius of a globe on the 1920 x 1080 layout, in pixels: a disc from GlobeDisc up, one point of light below GlobePoint.
inline constexpr float GlobeDisc = 2.5f, GlobePoint = 1.0f;
enum class Surface { Saturn, Jupiter, Proxima };
struct PlanetView
{
  Surface surface = Surface::Saturn;
  std::array<float, 3> colour{1.0f, 0.96f, 0.90f};
  std::array<Globe, MaxGlobes> globes;   // far globes first
  int count = 0;
  Vec3 star;                     // unit direction from the planet to the star of the planet
  float starLight = 1;           // light of a white surface that faces the star
};
// The Sun shows as a free point of light at the origin. SunLight is the light from 1 parsec. Near the Sun the light
// holds at SunCap; beyond SunFar parsecs every catalogue star is brighter and the Sun is gone.
inline constexpr float SunLight = 35.2f, SunCap = 900, SunFar = 85;
inline constexpr std::array<float, 3> SunColour{1.0f, 0.96f, 0.90f};
// Share of the sunlight that reaches a camera at `camera` (from the centre of the planet, planet radii, sky axes):
// the globe hides the Sun, and the rings dim the Sun.
float SunShare(const Vec3d& camera);

// ---- The nebula: a cloud of gas round a group of hot stars, at the place of the Orion Nebula.
struct NebulaView
{
  Vec3 eye;                      // camera place from the centre of the cloud, in nebula radii, in the frame of the cloud
  Vec3 x, y, z;                  // the frame of the cloud in sky coordinates: unit vectors, right-handed
  float share = 0;               // 0: no nebula in the frame; 1: the cloud at full light
};
// The cloud shows at full light inside NebulaNear radii (the first key of the stop) and is gone beyond NebulaFar. A
// cloud keeps the same light per pixel at any distance, so between the two the light fades evenly on the log of the
// range: a small far cloud at full light looks brighter than the view at the stop. NebulaStars stars of the star
// group show with the cloud.
inline constexpr float NebulaNear = 5, NebulaFar = 42;
inline constexpr int NebulaStars = 7;

// ---- The red supergiant: a star of the catalogue that the flight visits (Betelgeuse). From far away the star is a
// point of the star field. Near the star a disc takes over, by the same sizes as a globe.
struct StarView
{
  Vec3 centre;                   // from the camera to the centre of the star, in star radii
  float drift = 0;               // slow drift of the convection cells
  float disc = 0;                // share of the star that draws as a disc; the point of the star field keeps the rest
};

// ---- The star cluster (the Pleiades): the stars are part of the star field; thin dust round the cluster reflects
// the light of the brightest members.
inline constexpr int ClusterLamps = 8;                // members that light the dust
struct Lamp { Vec3 place; float power; };             // place from the centre of the cluster in cloud radii
struct ClusterView
{
  Vec3 eye;                      // camera place from the centre of the cluster, in cloud radii (sky axes)
  std::array<Lamp, ClusterLamps> lamp;
  int lamps = 0;
  float share = 0;               // 0: no dust in the frame; 1: the dust at full light
};
// The dust shows at full light inside ClusterNear radii (the second key of the stop) and is gone beyond ClusterFar,
// with the fade of the nebula. The red supergiant stands 25 radii from the cluster: the dust must end before that stop.
inline constexpr float ClusterNear = 4, ClusterFar = 24;

// ---- The galaxy view. Near the plane of the galaxy the sky map and the catalogue stars show the Milky Way as the
// Sun sees the galaxy. High over the plane a model of the galaxy takes over from the sky map, the far galaxies take
// over from the stars, and the camera opens up for the faint light outside the star layer.
struct Handover
{
  float sky;                     // share of the sky map; the model of the galaxy takes the rest
  float stars;                   // share of the catalogue stars; the far galaxies take the rest
  float open;                    // gain on every light of the frame: the opening of the camera
};
// Heights over the plane in parsecs. Every other stop stays below 150 parsecs, so the handover starts above that
// height. The camera opens up by even steps of the exposure once the sky map is gone.
inline constexpr float SkyLow = 200, SkyHigh = 500, StarsLow = 400, StarsHigh = 1000, OpenLow = 500, OpenHigh = 1200, OpenMost = 256;
Handover HandoverAt(float height);
// Music adds light to the model by rings round the centre: GalaxyRings even rings out to GalaxyReach kiloparsecs.
inline constexpr int GalaxyRings = 64;
inline constexpr float GalaxyReach = 19.2f;
struct GalaxyView
{
  Vec3 eye;                      // camera place in kiloparsecs, galactic axes, the Sun at the origin
  Vec3 x, y, z;                  // galactic axes in sky coordinates: toward the centre, toward longitude 90, north
  float gain = 0;                // light gain of the model; 0: no model in the frame
  float far = 0;                 // light gain of the far galaxies
  float open = 0;                // share of the opening of the camera, on the log scale of the gain: 1 high over the plane
  // Music: extra light of each ring as a share of the light of the model. The last ring stays 0, because the
  // renderer holds that value past GalaxyReach.
  std::array<float, GalaxyRings> lift{};
};

struct Frame
{
  Vec3 right, up, forward;       // camera axes in sky (ICRS) coordinates; right = forward cross up
  Vec3 eye;                      // camera place in parsecs, the Sun at the origin
  Vec3 nuclearEye;               // parsecs from Sagittarius A*, before conversion to float
  Vec3 pulse;                    // bass light, treble light, signed stellar displacement
  float approach = 0;            // visible depth tracers on the way through the nuclear cluster
  float nucleus = 0;             // inward progress across the bulge and nuclear cluster
  HoleView hole;
  PlanetView planet;
  NebulaView nebula;
  StarView star;
  ClusterView cluster;
  GalaxyView galaxy;
  std::array<Point, MaxBodies> points;   // story bodies as seen from the camera, and free lights
  int pointCount = 0;
  float sky = 1, stars = 1;      // gain of the sky map and of the star field
  float fade = 1;                // fade of the scene: the fade-in after start, and the black seam of the hour
  float clockFade = 1;           // fade of the clock: the fade-in after start. The clock stays through the black seam.
  bool fixedExposure = false;     // Music uses the exposure limit and skips the meter.
  float meter = 1;               // share of the exposure rate. Music slows the meter, so a kick never dims the rest of the frame.
  float target = 0.045f;         // mean light of the finished frame that the camera exposes for
  float limit = 1;               // largest exposure for this frame
  float clockX = 0, clockY = 0;  // clock origin on the 1920 x 1080 layout
};
class MusicResponse
{
public:
  void Advance(const StarlightAudio& audio, float dt);
  // Adds the music to the frame. The first galaxy view after a kick places the supernovae of that kick.
  void Apply(Frame& frame);
private:
  // A kick. `site` holds the supernovae in the galaxy view: rows of baked::GalaxyDensePlaces, -1 before the
  // first galaxy view, -2 for no supernova.
  struct Flare { float age = 3, radius = 10, phase = 0, strength = 0; unsigned seed = 0; std::array<short, 3> site{-1, -1, -1}; };
  struct Wave { float age = 3, strength = 0; unsigned seed = 0; };   // a sharp note: a ripple out along the arms
  void LightGalaxy(Frame& frame);
  // 16 kicks at the 0.14 second rate of the detector outlast a supernova, and 12 sharp notes at the 0.105 second
  // rate outlast the twinkles of a ripple: no slot serves again in the fade.
  std::array<Flare, 16> m_flares{};
  std::array<Wave, 12> m_waves{};
  unsigned m_slot = 0, m_count = 0, m_bass = 0, m_transient = 0, m_wave = 0;
  float m_low = 0, m_push = 0, m_velocity = 0;
  float m_beat = 0, m_body = 0, m_spark = 0, m_jetAge = 0, m_jet = 0, m_intensity = 1;
};
// A launch starts at a random time of the hour before LaunchEnd: not inside the last minutes at the hole and not
// inside the black seam.
inline constexpr double LaunchEnd = 3470;
class Scene
{
public:
  Scene(std::uint32_t seed, const Settings& settings);
  // The frame `seconds` after the launch.
  Frame At(double seconds) const;
  Frame Orbit(double seconds) const;
  // The time of the hour at which this launch begins.
  double Start() const { return m_start; }
private:
  Settings m_settings;
  double m_start;
  std::array<float, 4> m_phase;                       // glide start phases: target x, target y, clock x, clock y
};
// Position on a glide after `seconds`: constant speed, there and back, with a smooth turn.
float GlideAt(const Glide& glide, float phase, double seconds);

// ---- Exposure. The camera meters the finished frame and steps the exposure toward the target of the scene.
inline constexpr float ExposureCap = 64, ExposureFloor = 1.0f / 256;
inline constexpr float ExposureRate = 8;              // share of the gap to the target that closes per second
// The exposure for the next frame. `mean` is the mean light that the meter read, `seconds` the frame time.
float NextExposure(float exposure, float mean, float target, float limit, float seconds);
}
