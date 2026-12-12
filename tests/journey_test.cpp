// Host checks for the camera path of the hour. Each block names the failure the check guards against.
//
// The path:
//  - the camera jumps: the place, or the range and direction against the object in focus, change by more
//    than a frame of travel. A mix-up of units shows here: 1e-5 parsecs are 50 hole masses;
//  - the picture shows a jump: the camera place changes at the seam of the hour while the fade is above zero;
//  - the hour does not loop: the pose at a time differs from the pose one hour later;
//  - a key list runs backward in time, or two stops overlap, so one time has two places;
//  - the camera is not at the object of a stop at the time mark of that stop.
// Flights:
//  - a flight does not run on the line between the two objects, so the object behind swings across the view;
//  - the top speed of a flight is far from the speed of the flight mock (5 parsecs per second), or the speed jumps;
//  - the camera does not face the next stop on the last part of a flight, or turns the long way round to that stop;
//  - nothing on the screen moves for a long time: the object is a point, the stars stand still and the camera does not turn.
// The view:
//  - the view axes shear, mirror or turn by a jump;
//  - the look target sits on the axis of an object, where the up direction of the picture is undefined.
// Near the hole:
//  - a camera that hovers comes to the horizon, or the camera enters the disk.
// The fall, at the end of the hour:
//  - the camera still drifts when the release starts, so the picture of a hover does not fit the motion;
//  - the camera lets go of the hover inside the horizon, where no camera can hover, or hovers again after the release;
//  - the radius rises during the fall;
//  - the film speed of the free fall is not the stated speed: 2.5 times the radius in hole masses against the
//    time of the camera, for a hole of four million Suns (one hole mass is 19.7 seconds);
//  - the picture stays lit where the ring of the disk is thinner than a pixel (inside 0.05 hole masses), or goes
//    black long before;
//  - the glide of the look target still moves the view, or the view inside the horizon sinks into the shadow.
#include "Baked.h"
#include "Journey.h"
#include "Paths.h"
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
const double Pi = 3.14159265358979323846;
double Angle(const Vec3d& a, const Vec3d& b) { return std::acos(std::clamp(Dot(a, b), -1.0, 1.0)); }
bool Galaxy(int stop) { return StopAt(stop).object == Object::Galaxy; }
// The flight after stop `index` runs from the last key of that stop to the first key of the next stop.
double Leave(int index) { return StopAt(index).keys[StopAt(index).count - 1].time; }
double Arrive(int index) { return StopAt(index).keys[0].time; }
// The rise out of the galaxy, with the flights into and out of that stop, is far faster than a flight between near stops.
bool Fast(double seconds)
{
  for (int index = 0; index < StopCount; ++index)
    if (Galaxy(index)) return seconds >= Leave(index - 1) && seconds <= Arrive(index + 1);
  return false;
}
// Radius of the part of an object that shows light, in units of the object.
double Extent(Object object) { return object == Object::Hole ? baked::DiskOuter : object == Object::Planet ? 2.4 : object == Object::Galaxy ? 20 : 1; }
}

int main()
{
  // The flight must reach the actual Galactic centre once, with a continuous inward approach.
  const Object itinerary[] = {Object::Planet, Object::Jupiter, Object::Proxima, Object::Cluster, Object::Star,
                              Object::Nebula, Object::Galaxy, Object::Hole};
  static_assert(sizeof(itinerary) / sizeof(*itinerary) == StopCount);
  for (int i = 0; i < StopCount; ++i) Check(StopAt(i).object == itinerary[i], "wrong Milky Way stop order");
  const Stop& centre = StopAt(StopCount - 1);
  Check(Length(centre.place - StopAt(StopCount - 2).place) < 1e-7 && std::fabs(Length(centre.place) - 8000) < 1e-7,
        "Sagittarius A* is outside the Galactic centre");
  for (double t = centre.keys[0].time; t < centre.mark; t += 0.25)
    Check(PoseAt(t + 0.25).range < PoseAt(t).range, "the approach to the nuclear cluster reverses");

  // ---- key lists
  for (int index = 0; index < StopCount; ++index)
  {
    const Stop& stop = StopAt(index);
    Check(stop.count >= 3, "a stop has too few keys");
    for (int k = 1; k < stop.count; ++k) Check(stop.keys[k].time > stop.keys[k - 1].time, "a key list runs backward in time");
    Check(stop.mark >= Arrive(index) && stop.mark <= Leave(index), "the time mark of a stop lies outside the stop");
    if (index > 0) Check(Arrive(index) > Leave(index - 1) + 10, "two stops overlap, or leave no time for the flight");
    Check(std::fabs(Length(stop.node) - 1) < 1e-9 && std::fabs(Length(stop.axis) - 1) < 1e-9 && std::fabs(Dot(stop.node, stop.axis)) < 1e-9,
          "the frame of an object is not orthonormal");
  }
  Check(Arrive(0) == 0 && Leave(StopCount - 1) <= SeamStart, "the stops do not fill the hour from the start to the seam");

  // ---- the whole hour, frame by frame
  const double frame = 1.0 / 60;
  Pose before = PoseAt(0);
  double stillSeconds = 0, worstStill = 0;
  for (int n = 1; n <= 3600 * 60; ++n)
  {
    const double t = n * frame;
    const Pose pose = PoseAt(t);
    const Stop& stop = StopAt(pose.stop);
    const bool finite = std::isfinite(Length(pose.eye)) && std::isfinite(pose.range) && pose.range > 0 && std::isfinite(pose.speed);
    Check(finite, "the pose holds a value that is no number");
    if (!finite) break;
    // The view axes.
    Check(std::fabs(Length(pose.forward) - 1) < 1e-9 && std::fabs(Length(pose.up) - 1) < 1e-9 && std::fabs(Dot(pose.forward, pose.up)) < 1e-9
          && Length(Cross(pose.forward, pose.up) - pose.right) < 1e-9, "the view axes shear or mirror");
    const bool open = pose.fade > 0 || before.fade > 0;
    if (open)
    {
      // Travel per frame: 7 parsecs per second on a flight between the near stops; the rise out of the galaxy is faster.
      const bool far = Fast(t);
      Check(Length(pose.eye - before.eye) <= (far ? 700.0 : 7.0) * frame, "the camera place jumps");
      Check(Angle(pose.forward, before.forward) < 4.5e-3 && Angle(pose.up, before.up) < 4.5e-3, "the view turns by a jump");
      // While the object shows as more than a point, the view of the object changes by small steps. Farther out
      // the object is a point, and the check of the camera place above covers a jump.
      if (pose.stop == before.stop && 2 * Extent(stop.object) / pose.range * baked::Focal > 3)
      {
        Check(std::fabs(std::log(pose.range / before.range)) < 0.05, "the range to the object in focus jumps");
        Check(Angle(pose.away, before.away) < 0.01, "the direction to the object in focus jumps");
      }
      Check(std::fabs(pose.speed - before.speed) <= (far ? 40.0 : 0.02), "the speed jumps");
    }
    else
      Check(pose.fade == 0 && before.fade == 0, "the fade is negative");
    // Near the hole: outside the horizon and outside the disk.
    if (stop.object == Object::Hole)
    {
      const double height = pose.range * Dot(pose.away, stop.axis), inPlane = std::sqrt(std::max(pose.range * pose.range - height * height, 0.0));
      Check(pose.release == 1 || pose.range > 2.5, "a camera that hovers comes to the horizon");
      // The disk is a thin sheet from the inner to the outer edge. The camera keeps 2.5 hole masses over that sheet.
      Check(inPlane > baked::DiskOuter + 8 || inPlane < baked::DiskInner - 0.5 || std::fabs(height) > 2.5, "the camera enters the disk");
      // The look target must not sit on the disk axis while the hole is in view.
      if (!pose.flight) Check(std::fabs(Dot(pose.away, stop.axis)) < 0.985, "the camera sits on the axis of the hole, where up is undefined");
    }
    Check(pose.release >= 0 && pose.release <= 1 && pose.steady >= 0 && pose.steady <= 1 && (t >= FallStart - 60 || (pose.release == 0 && pose.steady == 0)),
          "the camera falls or holds the view outside the fall");
    // Something moves: the object in focus changes size or turns, the stars drift, or the camera turns.
    if (n % 60 == 0)
    {
      const Pose soon = PoseAt(t + 1);
      const double size = 2 * Extent(stop.object) / pose.range * baked::Focal;   // pixels across the object
      const double zoom = std::fabs(std::log(soon.range / pose.range)), swing = soon.stop == pose.stop ? Angle(soon.away, pose.away) : 1;
      // Near the hole the gas of the disk flows in the picture.
      const bool object = size > 3 && (zoom > 0.01 || swing > 0.0008 || (stop.object == Object::Hole && size > 200));
      const bool stars = pose.speed > 0.15, turn = Angle(soon.forward, pose.forward) > 0.006;
      stillSeconds = object || stars || turn || pose.fade < 1 ? 0 : stillSeconds + 1;
      worstStill = std::max(worstStill, stillSeconds);
    }
    before = pose;
  }
  Check(worstStill <= 12, "nothing on the screen moves for more than 12 seconds");

  // ---- the fall
  {
    Check(PoseAt(FallStart).speed == 0 && PoseAt(FallStart).release == 0 && std::fabs(PoseAt(FallStart).range - FallFrom) < 1e-9,
          "the camera still drifts when the release starts");
    double last = PoseAt(FallStart).range;
    bool released = false;
    for (double t = FallStart + 0.05; t < SeamStart; t += 0.05)
    {
      const Pose pose = PoseAt(t), soon = PoseAt(t + 0.05);
      Check(StopAt(pose.stop).object == Object::Hole && !pose.flight, "the fall is not at the hole");
      Check(pose.range < last, "the radius rises during the fall");
      Check(pose.steady == 1, "the glide of the look target still moves the view of the fall");
      Check(!released || pose.release == 1, "the camera hovers again after the release");
      released |= pose.release == 1;
      if (pose.range < 2.6) Check(pose.release == 1, "the camera lets go of the hover inside the horizon");
      // Film speed: the fall of the radius per second of film against true free fall, dr = -sqrt(2 / r) per hole mass of time.
      if (pose.release == 1 && t + 0.05 < SeamStart)
      {
        const double middle = 0.5 * (pose.range + soon.range), speed = (pose.range - soon.range) / 0.05 * MassSeconds / std::sqrt(2 / middle);
        Check(std::fabs(speed / middle - FilmSpeed) < 0.03, "the film speed of the free fall is not the stated speed");
      }
      // Inside the horizon the view rides over the edge of the shadow.
      if (pose.range < 2)
        Check(Angle(pose.forward, pose.away * -1.0) > ShadowAngle(Moving(pose.range, 0)), "the view of the fall sinks into the shadow");
      last = pose.range;
    }
    Check(released, "the camera never falls freely");
    const double end = PoseAt(SeamStart - 0.01).range;
    Check(end > 0.045 && end < 0.07 && PoseAt(SeamStart - SeamFade - 0.5).fade == 1, "the fall ends at the wrong radius for the black seam");
    for (double t = SeamStart; t < HourSeconds; t += 0.7) Check(PoseAt(t).fade == 0, "the picture stays lit where the ring of the disk is thinner than a pixel");
  }

  // ---- the seam and the loop
  Check(PoseAt(SeamStart + 1).fade == 0 && PoseAt(HourSeconds - 0.01).fade == 0 && PoseAt(0).fade == 0, "the picture is not black at the seam of the hour");
  Check(PoseAt(RiseSeconds + 1).fade == 1 && PoseAt(SeamStart - SeamFade - 1).fade == 1, "the picture is dark outside the seam");
  for (double t : {12.5, 700.25, 1337.0, 2222.2, 3400.0})
  {
    const Pose a = PoseAt(t), b = PoseAt(t + HourSeconds), c = PoseAt(t - HourSeconds);
    Check(Length(a.eye - b.eye) < 1e-9 && Length(a.eye - c.eye) < 1e-9 && Length(a.forward - b.forward) < 1e-12 && a.stop == b.stop, "the hour does not loop");
  }

  // ---- stops and flights
  for (int index = 0; index < StopCount; ++index)
  {
    const Stop& stop = StopAt(index);
    const Pose at = PoseAt(stop.mark);
    Check(at.stop == index && !at.flight, "the camera is not at the stop at the time mark");
    // At the mark the object fills a good part of the view: closer than 25 radii for a body, 500 masses for the hole.
    Check(at.range < (stop.object == Object::Hole ? 500 : 30), "the camera is far from the object at the time mark");
    Check(std::fabs(Angle(at.forward, at.away) - Pi) < 1e-6, "the camera does not look at the object of the stop");
    if (index + 1 == StopCount) continue;
    const double leave = Leave(index), arrive = Arrive(index + 1);
    const Stop& next = StopAt(index + 1);
    // The flight runs on the line between the two key places. Where the next stop sets no place by keys, that line
    // passes through both objects, so neither object swings across the view.
    const Vec3d from = PoseAt(leave).eye, to = PoseAt(arrive).eye, line = Unit(to - from);
    for (double part : {0.1, 0.3, 0.5, 0.7, 0.9})
    {
      const Pose mid = PoseAt(leave + part * (arrive - leave));
      Check(mid.flight, "a flight is missing between two stops");
      Check(Length(Cross(mid.eye - from, line)) < 1e-6 * Length(to - from), "a flight leaves the straight line");
      if (!Galaxy(index) && !Galaxy(index + 1))
        Check(Angle(Unit(stop.place - mid.eye), line * -1) < 1e-3 && Angle(Unit(next.place - mid.eye), line) < 1e-3, "an object swings across the view on a flight");
      if (part >= 0.7) Check(Angle(mid.forward, Unit(next.place - mid.eye)) < 1e-6, "the camera does not face the next stop on the last part of a flight");
    }
    // The turn to the next stop: the view axis sweeps the angle between the two objects. A turn that also rolls the
    // picture sweeps a little more; the long way round a quarter turn sweeps three times as much.
    double swept = 0;
    Vec3d axis = PoseAt(leave - 30).forward;
    const Vec3d first = axis;
    for (double t = leave - 30; t <= leave + 0.7 * (arrive - leave); t += 0.05)
    {
      const Vec3d now = PoseAt(t).forward;
      swept += Angle(axis, now);
      axis = now;
    }
    Check(swept < 1.35 * Angle(first, axis) + 0.2, "the camera turns the long way round to the next stop");
    double top = 0;
    for (double t = leave; t <= arrive; t += 0.1) top = std::max(top, PoseAt(t).speed);
    if (!Galaxy(index) && !Galaxy(index + 1))
    {
      // Within the Solar System and out to Proxima, test against the actual shorter flight length.
      const double mean = Length(to - from) / (arrive - leave);
      Check(top >= mean && top <= 2.1 * mean && top < 6.5, "the flight speed does not match the leg length");
    }
  }
  if (failures) return 1;
  std::cout << "PASS: journey\n";
  return 0;
}
