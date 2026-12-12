#pragma once
// The camera path of the hour: stops at objects, and flights between the stops. No graphics calls.
// Places are parsecs in sky (ICRS) axes with the Sun at the origin. Times are seconds on the hour.
//
// At a stop the camera follows keys in the frame of the object: range, elevation over the plane of the
// object, azimuth round the axis. The range runs on a log scale, so one law serves a view from a few
// radii and the far view where the object is a point. A flight is a straight line between the last key
// of one stop and the first key of the next. The speed follows a smooth ease over the distance.
// The hour ends in black: the path has no flight from the last stop to the first stop.
#include "Vector.h"
namespace starlight
{
inline constexpr double HourSeconds = 3600;
inline constexpr double MassParsec = 1.91e-7;        // one hole mass in parsecs: a hole of four million Suns

enum class Object { Planet, Jupiter, Proxima, Cluster, Star, Nebula, Galaxy, Hole };
struct Key
{
  double time;                 // seconds on the hour
  double range;                // distance from the object, in units of the object
  double elevation, azimuth;   // degrees: over the plane of the object, and round the axis from the node line
  double roll;                 // degrees: turn of the picture round the view axis
};
struct Stop
{
  Object object;
  double mark;                 // the time mark of the circuit: the camera has arrived
  Vec3d place;                 // parsecs
  double unit;                 // parsecs per unit of the object
  Vec3d node, axis;            // frame of the object in sky coordinates: unit vectors at right angles
  const Key* keys;
  int count;
};
inline constexpr int StopCount = 8;
const Stop& StopAt(int index);
// The fall through the horizon ends the hour. At FallStart the camera stands still FallFrom hole masses out. The
// camera lets go over ReleaseSeconds and then falls freely. The fall is the true free fall of a hole of four
// million Suns (one hole mass is MassSeconds of time), shown at a film speed that follows the radius: the film
// runs FilmSpeed times the radius in hole masses faster than the camera's own time. That is 15 times at 6 hole
// masses, 5 times at the horizon, real time at 0.4 hole masses and slow motion below. With that law the square
// root of the radius falls at a constant rate. The film speed is a choice; the path is physics.
// The picture is black from SeamStart, where the ring of the disk gets thinner than a pixel, to the end of the hour.
inline constexpr double MassSeconds = 19.7, FallFrom = 18, ReleaseSeconds = 10, FilmSpeed = 2.5;
inline constexpr double FallStart = 3530, FallSeconds = 49.8, SeamStart = FallStart + FallSeconds, SeamFade = 1, RiseSeconds = 6;

struct Pose
{
  Vec3d eye;                   // camera place in parsecs
  int stop = 0;                // the stop that the camera relates to; on a flight, the nearer end
  Vec3d away;                  // unit vector from that object to the camera
  double range = 0;            // distance to that object, in units of the object
  Vec3d right, up, forward;    // view axes: the look target sits on the view axis; right = forward cross up
  double speed = 0;            // parsecs per second
  bool flight = false;         // between two stops
  double fade = 1;             // 0 in the black seam, 1 in the open hour
  double release = 0;          // at the hole: the share of the free-fall speed. 0 for a camera that hovers, 1 in free fall
  double steady = 0;           // 1: the view holds the path; 0: the look target glides over the screen
};
Pose PoseAt(double seconds);
}
