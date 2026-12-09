#include "Journey.h"
#include <algorithm>
#include <array>
#include <vector>
namespace starlight
{
namespace
{
constexpr double Pi = 3.14159265358979323846, Degree = Pi / 180;
Vec3d FromSky(double raDegrees, double decDegrees)
{
  const double ra = raDegrees * Degree, dec = decDegrees * Degree;
  return {std::cos(dec) * std::cos(ra), std::cos(dec) * std::sin(ra), std::sin(dec)};
}
double Smooth(double low, double high, double value)
{
  const double t = std::clamp((value - low) / (high - low), 0.0, 1.0);
  return t * t * (3 - 2 * t);
}

// ---- Places and frames.
const Vec3d GalaxyCentre = FromSky(266.405, -28.936), GalaxyPole = FromSky(192.859, 27.128);
// An object without a frame of its own takes the plane of the galaxy.
const Vec3d GalaxyNode = Unit(GalaxyCentre - GalaxyPole * Dot(GalaxyCentre, GalaxyPole));
// The disk of the hole. This tilt gives a low first view from the nebula, the cluster and the red supergiant.
const Vec3d DiskNormal = FromSky(148.64, 23.23);
const Vec3d DiskNode = Unit(Cross(DiskNormal, GalaxyCentre));
// The hole stands where the catalogue sky is still dense: 9 of 10 bright stars of the sky of the Sun show there.
const Vec3d HolePlace = FromSky(97, -24) * 140.0;

// ---- Keys. `Auto` marks a direction that the path sets: the first two keys of a stop face the stop before, the
// last two keys face the stop after. A flight then runs on the line through both objects, and the camera moves
// straight away from one object and straight toward the next. In a stop with such a start, the azimuth of a
// key counts from the azimuth of that start.
constexpr double Auto = 1e9;
// Range where an object is a point of about one pixel, in units of the object: the hole with the disk, a planet, a star.
constexpr double Far = 1e5, FarPlanet = 4000, FarStar = 3000;
// Time, range, elevation, azimuth, roll.
constexpr Key PlanetKeys[] = {
  {0, 9.0, 12, 250, 6}, {110, 7.4, 8, 215, 8}, {220, 9.0, 6, 180, 4}, {275, 14, Auto, Auto, 2}, {310, FarPlanet, Auto, Auto, 0}};
constexpr Key NebulaKeys[] = {
  {460, 5.0, Auto, Auto, 0}, {480, 3.3, Auto, Auto, 4}, {580, 2.2, 8, -40, 6}, {690, 1.9, -6, -15, 2}, {780, 2.6, 10, 5, 0},
  {800, 3.2, Auto, Auto, 0}, {820, 5.0, Auto, Auto, 0}};
// Hole I: a far view, then a low orbit against the gas, then down through the disk plane well outside the disk.
constexpr Key HoleOneKeys[] = {
  {925, Far, Auto, Auto, 8}, {960, 430, Auto, Auto, 8}, {1040, 300, 14, 14, 10}, {1120, 200, 10, 30, 12}, {1200, 150, 7.5, 46, 10},
  {1260, 125, 6.5, 60, 6}, {1300, 150, Auto, Auto, 4}, {1335, Far, Auto, Auto, 4}};
constexpr Key ClusterKeys[] = {
  {1400, 12, Auto, Auto, 0}, {1440, 4.0, Auto, Auto, 3}, {1520, 2.0, 14, 110, 6}, {1600, 1.6, -5, 230, 2}, {1680, 3.6, Auto, Auto, 0},
  {1700, 12, Auto, Auto, 0}};
// Hole II: up through the disk plane and over the pole, with the gas cloud below.
constexpr Key HoleTwoKeys[] = {
  {1765, Far, Auto, Auto, 0}, {1800, 300, Auto, Auto, 0}, {1870, 220, 12, 12, 4}, {1950, 140, 48, 25, 8}, {2020, 112, 78, 45, 6},
  {2070, 115, 72, 65, 2}, {2100, 150, Auto, Auto, 0}, {2135, Far, Auto, Auto, 0}};
// The rise out of the Milky Way: from just over the hole, slowly at first, to a place high over the disk of the
// galaxy, and back. The keys are places against the galactic centre, in kiloparsecs: 1, 30 and 250 parsecs over
// the hole, 3 kiloparsecs up, the top at 15 kiloparsecs, and the same way down.
constexpr Key GalaxyKeys[] = {
  {2147, 8.083258, -0.25918, -0.75638, 0}, {2162, 8.085178, -0.05361, -0.75619, 0}, {2182, 8.105958, 1.50173, -0.75451, 1},
  {2217, 9.486839, 18.43506, 0.0, 3}, {2310, 27.092445, 33.61851, -12.80427, 7}, {2420, 14.840831, 28.14295, -6.58194, 3},
  {2485, 8.065735, 1.50923, -0.61614, 1}, {2515, 8.081153, -0.05364, -0.74239, 0}, {2533, 8.083258, -0.25918, -0.75638, 0}};
// Hole III: down through the disk plane, a view from below, and up again.
constexpr Key HoleThreeKeys[] = {
  {2545, Far, Auto, Auto, 0}, {2580, 260, Auto, Auto, 0}, {2640, 160, 10, -18, -4}, {2700, 90, -18, -38, -8}, {2750, 74, -25, -55, -6},
  {2790, 90, -8, -70, -2}, {2810, 130, Auto, Auto, 0}, {2845, Far, Auto, Auto, 0}};
constexpr Key StarKeys[] = {
  {2905, FarStar, Auto, Auto, 0}, {2940, 14, Auto, Auto, 3}, {2990, 8, -5, -110, 6}, {3040, 5.5, 5, -230, 2}, {3080, 12, Auto, Auto, 0},
  {3105, FarStar, Auto, Auto, 0}};
// Hole IV: a close pass low over the disk, with the gas.
constexpr Key HoleFourKeys[] = {
  {3165, Far, Auto, Auto, 0}, {3210, 220, Auto, Auto, 0}, {3270, 90, 9, -30, 4}, {3330, 58, 6, -75, 8}, {3390, 52, 10, -130, 6},
  {3440, 60, 14, -170, 2}, {3480, 75, 20, -200, 0}, {3575, 120, 28, -230, 0}};

template <int N> Stop Make(Object object, double mark, const Vec3d& place, double unit, const Vec3d& node, const Vec3d& axis, const Key (&keys)[N])
{
  return {object, mark, place, unit, node, axis, keys, N};
}
const Stop Stops[StopCount] = {
  Make(Object::Planet, 0, Vec3d{}, 1.9531e-9, GalaxyNode, GalaxyPole, PlanetKeys),                       // the radius of Saturn
  Make(Object::Nebula, 480, FromSky(83.82, -5.39) * 410.0, 6.0, GalaxyNode, GalaxyPole, NebulaKeys),      // the place of the Orion Nebula
  Make(Object::Hole, 960, HolePlace, MassParsec, DiskNode, DiskNormal, HoleOneKeys),
  Make(Object::Cluster, 1440, FromSky(56.75, 24.12) * 135.0, 3.2, GalaxyNode, GalaxyPole, ClusterKeys),   // the Pleiades
  Make(Object::Hole, 1800, HolePlace, MassParsec, DiskNode, DiskNormal, HoleTwoKeys),
  Make(Object::Galaxy, 2220, GalaxyCentre * 8000.0, 1000.0, GalaxyNode * -1.0, GalaxyPole, GalaxyKeys),
  Make(Object::Hole, 2580, HolePlace, MassParsec, DiskNode, DiskNormal, HoleThreeKeys),
  Make(Object::Star, 2940, FromSky(88.7929, 7.4071) * 131.06, 1.7225e-5, GalaxyNode, GalaxyPole, StarKeys),   // Betelgeuse, 764 Sun radii
  Make(Object::Hole, 3210, HolePlace, MassParsec, DiskNode, DiskNormal, HoleFourKeys),
};

// ---- The frame of an object.
Vec3d Direction(const Stop& stop, double elevation, double azimuth)
{
  const Vec3d side = Cross(stop.node, stop.axis);
  return (stop.node * std::cos(azimuth) + side * std::sin(azimuth)) * std::cos(elevation) + stop.axis * std::sin(elevation);
}
void Angles(const Stop& stop, const Vec3d& direction, double& elevation, double& azimuth)
{
  elevation = std::asin(std::clamp(Dot(direction, stop.axis), -1.0, 1.0));
  azimuth = std::atan2(Dot(direction, Cross(stop.node, stop.axis)), Dot(direction, stop.node));
}

// ---- The keys of one stop, ready for use: log range, elevation, azimuth and roll by time, with slopes that
// keep each value between the keys (monotone cubic, so the camera never dips past a key).
enum { Range, Elevation, Azimuth, Roll, Channels };
struct Track
{
  std::vector<double> time;
  std::array<std::vector<double>, Channels> value, slope;
  // Value and rate of one channel. Times outside the keys take the end key.
  double At(int channel, double seconds, double* rate = nullptr) const
  {
    const int last = static_cast<int>(time.size()) - 1;
    seconds = std::clamp(seconds, time.front(), time.back());
    int k = 0;
    while (k + 2 <= last && seconds > time[k + 1]) ++k;
    const double h = time[k + 1] - time[k], u = (seconds - time[k]) / h;
    const std::vector<double>& v = value[channel];
    const std::vector<double>& m = slope[channel];
    const double u2 = u * u, u3 = u2 * u;
    if (rate) *rate = (6 * u2 - 6 * u) / h * (v[k] - v[k + 1]) + (3 * u2 - 4 * u + 1) * m[k] + (3 * u2 - 2 * u) * m[k + 1];
    return (2 * u3 - 3 * u2 + 1) * v[k] + (u3 - 2 * u2 + u) * h * m[k] + (3 * u2 - 2 * u3) * v[k + 1] + (u3 - u2) * h * m[k + 1];
  }
};
void Slopes(const std::vector<double>& time, const std::vector<double>& value, std::vector<double>& slope)
{
  const int count = static_cast<int>(time.size());
  std::vector<double> secant(count - 1);
  for (int k = 0; k + 1 < count; ++k) secant[k] = (value[k + 1] - value[k]) / (time[k + 1] - time[k]);
  slope.assign(count, 0.0);
  // End slope from the two intervals at that end, held to the sign and to three times the slope of the end interval.
  const auto end = [](double near, double next, double nearSlope, double nextSlope)
  {
    const double m = ((2 * near + next) * nearSlope - near * nextSlope) / (near + next);
    if (m * nearSlope <= 0) return 0.0;
    return nearSlope * nextSlope <= 0 && std::fabs(m) > 3 * std::fabs(nearSlope) ? 3 * nearSlope : m;
  };
  slope.front() = count > 2 ? end(time[1] - time[0], time[2] - time[1], secant[0], secant[1]) : secant.front();
  slope.back() = count > 2 ? end(time[count - 1] - time[count - 2], time[count - 2] - time[count - 3], secant[count - 2], secant[count - 3]) : secant.back();
  for (int k = 1; k + 1 < count; ++k)
  {
    if (secant[k - 1] * secant[k] <= 0) continue;
    const double before = time[k] - time[k - 1], after = time[k + 1] - time[k];
    const double w1 = 2 * after + before, w2 = after + 2 * before;
    slope[k] = (w1 + w2) / (w1 / secant[k - 1] + w2 / secant[k]);
  }
}

// ---- View axes as a turn, to blend two views.
struct Axes { Vec3d right, up, forward; };
struct Quat { double w, x, y, z; };
Quat operator*(const Quat& a, const Quat& b)
{
  return {a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
          a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w};
}
Quat Inverse(const Quat& q) { return {q.w, -q.x, -q.y, -q.z}; }
// The turn that takes the camera axes (x right, y up, z back) to `axes`. Right, up and back make a right-handed set.
Quat TurnOf(const Axes& axes)
{
  const Vec3d& r = axes.right;
  const Vec3d& u = axes.up;
  const Vec3d f = axes.forward * -1.0;
  const double trace = r.x + u.y + f.z;
  Quat q;
  if (trace > 0)
  {
    const double s = std::sqrt(trace + 1) * 2;
    q = {s / 4, (u.z - f.y) / s, (f.x - r.z) / s, (r.y - u.x) / s};
  }
  else if (r.x > u.y && r.x > f.z)
  {
    const double s = std::sqrt(1 + r.x - u.y - f.z) * 2;
    q = {(u.z - f.y) / s, s / 4, (u.x + r.y) / s, (f.x + r.z) / s};
  }
  else if (u.y > f.z)
  {
    const double s = std::sqrt(1 + u.y - r.x - f.z) * 2;
    q = {(f.x - r.z) / s, (u.x + r.y) / s, s / 4, (f.y + u.z) / s};
  }
  else
  {
    const double s = std::sqrt(1 + f.z - r.x - u.y) * 2;
    q = {(r.y - u.x) / s, (f.x + r.z) / s, (f.y + u.z) / s, s / 4};
  }
  return q;
}
Axes AxesOf(const Quat& q)
{
  const double n = 1 / std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
  const double w = q.w * n, x = q.x * n, y = q.y * n, z = q.z * n;
  return {{1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)},
          {2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)},
          {-2 * (x * z + w * y), -2 * (y * z - w * x), -1 + 2 * (x * x + y * y)}};
}
// The view of an object from `eye`: the object on the view axis, the axis of the object up, then the roll.
Axes LookAt(const Stop& stop, const Vec3d& eye, double roll)
{
  const Vec3d forward = Unit(stop.place - eye), level = Unit(Cross(forward, stop.axis)), upright = Cross(level, forward);
  return {level * std::cos(roll) + upright * std::sin(roll), upright * std::cos(roll) - level * std::sin(roll), forward};
}

// ---- The plan of the hour: tracks of the stops and the flights between the stops.
constexpr double PanLead = 12, PanSeconds = 26;      // the camera turns to the next stop from 12 s before a flight to 26 s into the flight
struct Flight
{
  Vec3d from, line;            // start place and direction
  double length, start, end;   // parsecs, seconds
  double slopeIn, slopeOut;    // speed at both ends as a share of the mean speed
  double panStart, panEnd;
  Quat sense;                  // the turn from the view of the stop behind to the view of the stop ahead, at the start of the pan
};
struct Plan
{
  std::array<Track, StopCount> tracks;
  std::array<Flight, StopCount - 1> flights;
};
Vec3d PlaceAt(const Plan& plan, int index, double seconds)
{
  const Stop& stop = Stops[index];
  const Track& track = plan.tracks[index];
  return stop.place + Direction(stop, track.At(Elevation, seconds), track.At(Azimuth, seconds)) * (std::exp(track.At(Range, seconds)) * stop.unit);
}
// Speed of the camera on the track of a stop, in parsecs per second.
double SpeedAt(const Plan& plan, int index, double seconds)
{
  const Track& track = plan.tracks[index];
  double grow, rise, turn;
  const double range = std::exp(track.At(Range, seconds, &grow)), elevation = track.At(Elevation, seconds, &rise);
  track.At(Azimuth, seconds, &turn);
  return Stops[index].unit * range * std::sqrt(grow * grow + rise * rise + std::cos(elevation) * std::cos(elevation) * turn * turn);
}
// The turn between two views, with the sign that keeps the turn on the side of `sense`.
Quat Between(const Axes& from, const Axes& to, const Quat& sense)
{
  Quat turn = TurnOf(to) * Inverse(TurnOf(from));
  if (turn.w * sense.w + turn.x * sense.x + turn.y * sense.y + turn.z * sense.z < 0) turn = {-turn.w, -turn.x, -turn.y, -turn.z};
  return turn;
}
// The view on the way from `from` to `to`: share 0 gives `from`, share 1 gives `to`.
Axes Pan(const Axes& from, const Axes& to, double share, const Quat& sense)
{
  const Quat turn = Between(from, to, sense);
  const double sine = std::sqrt(turn.x * turn.x + turn.y * turn.y + turn.z * turn.z);
  if (sine < 1e-12) return from;
  const double half = share * std::atan2(sine, turn.w), s = std::sin(half) / sine;
  return AxesOf(Quat{std::cos(half), turn.x * s, turn.y * s, turn.z * s} * TurnOf(from));
}

Plan Build()
{
  Plan plan;
  // A key with a set direction has a place. A stop with open end keys takes the place of the object.
  const auto anchor = [](int index, bool first)
  {
    const Stop& stop = Stops[index];
    const Key& key = stop.keys[first ? 0 : stop.count - 1];
    if (key.elevation == Auto) return stop.place;
    return stop.place + Direction(stop, key.elevation * Degree, key.azimuth * Degree) * (key.range * stop.unit);
  };
  for (int index = 0; index < StopCount; ++index)
  {
    const Stop& stop = Stops[index];
    Track& track = plan.tracks[index];
    double inElevation = 0, inAzimuth = 0, outElevation = 0, outAzimuth = 0;
    const bool facesBack = stop.keys[0].elevation == Auto;
    if (facesBack) Angles(stop, Unit(anchor(index - 1, false) - stop.place), inElevation, inAzimuth);
    if (stop.keys[stop.count - 1].elevation == Auto) Angles(stop, Unit(anchor(index + 1, true) - stop.place), outElevation, outAzimuth);
    for (int k = 0; k < stop.count; ++k)
    {
      const Key& key = stop.keys[k];
      double elevation = key.elevation * Degree, azimuth = key.azimuth * Degree + (facesBack ? inAzimuth : 0);
      if (key.elevation == Auto && k < 2)
        elevation = inElevation, azimuth = inAzimuth;
      else if (key.elevation == Auto)
      {
        // The same direction counts a whole number of turns: take the count that is nearest to the key before.
        elevation = outElevation;
        azimuth = outAzimuth + 2 * Pi * std::round((track.value[Azimuth].back() - outAzimuth) / (2 * Pi));
      }
      track.time.push_back(key.time);
      track.value[Range].push_back(std::log(key.range));
      track.value[Elevation].push_back(elevation);
      track.value[Azimuth].push_back(azimuth);
      track.value[Roll].push_back(key.roll * Degree);
    }
    for (int channel = 0; channel < Channels; ++channel) Slopes(track.time, track.value[channel], track.slope[channel]);
  }
  for (int index = 0; index + 1 < StopCount; ++index)
  {
    Flight& flight = plan.flights[index];
    flight.start = plan.tracks[index].time.back(), flight.end = plan.tracks[index + 1].time.front();
    flight.from = PlaceAt(plan, index, flight.start);
    const Vec3d way = PlaceAt(plan, index + 1, flight.end) - flight.from;
    flight.length = Length(way);
    flight.line = way * (1 / flight.length);
    const double mean = flight.length / (flight.end - flight.start);
    flight.slopeIn = SpeedAt(plan, index, flight.start) / mean, flight.slopeOut = SpeedAt(plan, index + 1, flight.end) / mean;
    flight.panStart = flight.start - PanLead;
    flight.panEnd = flight.start + std::min(PanSeconds, 0.6 * (flight.end - flight.start));
    // The side of the turn stays as set here for the whole pan. A turn of nearly half a circle has two ways
    // of the same length: the camera then always turns to the right.
    const Vec3d eye = PlaceAt(plan, index, flight.panStart);
    const Axes from = LookAt(Stops[index], eye, plan.tracks[index].At(Roll, flight.panStart));
    const Axes to = LookAt(Stops[index + 1], eye, plan.tracks[index + 1].At(Roll, flight.end));
    Quat turn = TurnOf(to) * Inverse(TurnOf(from));
    if (turn.w < 0) turn = {-turn.w, -turn.x, -turn.y, -turn.z};
    const bool halfCircle = Dot(from.forward, to.forward) < -0.87;
    if (halfCircle && turn.x * from.up.x + turn.y * from.up.y + turn.z * from.up.z > 0) turn = {-turn.w, -turn.x, -turn.y, -turn.z};
    flight.sense = turn;
  }
  return plan;
}
const Plan& ThePlan()
{
  static const Plan plan = Build();
  return plan;
}
}

const Stop& StopAt(int index) { return Stops[std::clamp(index, 0, StopCount - 1)]; }

Pose PoseAt(double seconds)
{
  const Plan& plan = ThePlan();
  const double t = seconds - std::floor(seconds / HourSeconds) * HourSeconds;
  Pose pose;
  pose.fade = Smooth(0, RiseSeconds, t) * (1 - Smooth(SeamStart - SeamFade, SeamStart, t));
  int index = 0;
  while (index + 1 < StopCount && t >= plan.tracks[index + 1].time.front()) ++index;
  const Track& track = plan.tracks[index];
  const Stop& stop = Stops[index];
  const bool last = index + 1 == StopCount;
  if (last || t <= track.time.back())
  {
    // At a stop: the camera follows the keys of the object.
    pose.stop = index;
    pose.range = std::exp(track.At(Range, t));
    pose.away = Direction(stop, track.At(Elevation, t), track.At(Azimuth, t));
    pose.eye = stop.place + pose.away * (pose.range * stop.unit);
    pose.speed = SpeedAt(plan, index, std::min(t, track.time.back()));
    if (t > track.time.back()) pose.speed = 0;
    Axes axes = LookAt(stop, pose.eye, track.At(Roll, t));
    if (!last && t > plan.flights[index].panStart)
    {
      const Flight& flight = plan.flights[index];
      const double share = (t - flight.panStart) / (flight.panEnd - flight.panStart);
      const Axes ahead = LookAt(Stops[index + 1], pose.eye, plan.tracks[index + 1].At(Roll, flight.end));
      axes = Pan(axes, ahead, share * share * share * (share * (6 * share - 15) + 10), flight.sense);
    }
    pose.right = axes.right, pose.up = axes.up, pose.forward = axes.forward;
    return pose;
  }
  // On a flight: a straight line, with an ease over the distance that meets the speed of the stops at both ends.
  const Flight& flight = plan.flights[index];
  const double length = flight.end - flight.start, u = (t - flight.start) / length;
  const double u2 = u * u, u3 = u2 * u, u4 = u3 * u, u5 = u4 * u;
  const double share = flight.slopeIn * (u - 6 * u3 + 8 * u4 - 3 * u5) + (10 * u3 - 15 * u4 + 6 * u5) + flight.slopeOut * (-4 * u3 + 7 * u4 - 3 * u5);
  const double rate = flight.slopeIn * (1 - 18 * u2 + 32 * u3 - 15 * u4) + (30 * u2 - 60 * u3 + 30 * u4) + flight.slopeOut * (-12 * u2 + 28 * u3 - 15 * u4);
  pose.flight = true;
  pose.eye = flight.from + flight.line * (flight.length * share);
  pose.speed = flight.length * rate / length;
  pose.stop = u < 0.5 ? index : index + 1;
  const Stop& focus = Stops[pose.stop];
  const Vec3d offset = pose.eye - focus.place;
  pose.range = Length(offset) / focus.unit;
  pose.away = Unit(offset);
  const Axes ahead = LookAt(Stops[index + 1], pose.eye, plan.tracks[index + 1].At(Roll, flight.end));
  Axes axes = ahead;
  if (t < flight.panEnd)
  {
    const double part = (t - flight.panStart) / (flight.panEnd - flight.panStart);
    axes = Pan(LookAt(stop, pose.eye, track.At(Roll, flight.start)), ahead, part * part * part * (part * (6 * part - 15) + 10), flight.sense);
  }
  pose.right = axes.right, pose.up = axes.up, pose.forward = axes.forward;
  return pose;
}
}
