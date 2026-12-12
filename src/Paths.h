#pragma once
// Light paths round the hole for a camera at any radius, hovering or falling. No graphics calls.
// Lengths are hole masses. tools/paths.py is the reference; tests/paths_test.cpp compares both.
#include <vector>
namespace starlight
{
// Inner limit of the faint emission from gas that plunges past the last stable orbit.
inline constexpr float PlungeEdge = 5.0f;
// The inward extent needs 320 samples per side for the oblique rays of the final fall.
inline constexpr int PhaseHalf = 320;
// The camera near the hole. `beta` is the speed of free fall (from rest at infinity) past a hovering
// observer, `w` the radial speed of the camera against that free fall (outward positive), `gamma`
// the Lorentz factor of `w`. A hovering camera has w = beta. Inside the horizon no camera can hover.
struct CameraState { double radius, beta, w, gamma; };
CameraState Hovering(double radius);               // radius must exceed 2
CameraState Moving(double radius, double w);       // |w| < 1; w = 0 is free fall
// A camera that lets go of a hover: the proper radial speed of the camera is `share` (0 to 1) of sqrt(2 / radius),
// the speed of free fall. A share of 0 hovers and a share of 1 falls freely. Inside the horizon a small share cannot exist.
CameraState Falling(double radius, double share);
// Light that arrives from a look direction at angle `alpha` from the hole direction (camera frame).
struct Arrival
{
  double impact;     // impact parameter of the light path
  double slope;      // du/dphi at the camera of the path traced back from the camera (u = 1 / radius)
  double gain;       // energy of the light at the camera / energy far from the hole
  bool light;        // false: no light from outside arrives from that direction
};
Arrival Arriving(const CameraState& camera, double alpha);
// Angular radius of the shadow in the camera frame.
double ShadowAngle(const CameraState& camera);
// The sky angle (from the hole direction) seen at image angle shadow + exp(ln first + t ln(last / first)),
// t = index / (count - 1), with last = pi - shadow.
struct BendTable
{
  std::vector<double> angle, gain;
  double shadow = 0, first = 1e-6;
};
BendTable Bend(const CameraState& camera, int count = 1024);
// Star images by source angle pi (index / (count - 1))^2. Row 0: angle and light gain of the primary
// image, then of the secondary image. Row 1: their energy gains, then two zeros. 2 * count * 4 values.
std::vector<float> StarImages(const BendTable& bend, int count = 2048);
// 1 / radius along the paths traced back from the camera: rows by look angle (cubic spacing round the
// shadow edge, out to `widest`), columns by swept angle 0..span. An escaped path reads 0; a path that
// cannot come from outside reads 2.
struct OrbitTable
{
  std::vector<float> u;
  int rows = 0, cols = 0;
  double shadow = 0, widest = 0, span = 0;
};
OrbitTable Orbit(const CameraState& camera, int rows = 1024, int cols = 1024);
// 1D per-frame phase table along the look angle for the static universal geodesic texture:
// 2 * halfCount entries of 4 floats (turn, offset, bCoord, invPhiScale).
// Left half covers [0, shadow) with quadratic spacing toward shadow; right half covers [shadow + first, widest] log-spaced.
struct PhaseTable
{
  std::vector<float> data;
  int halfCount = 0;
  double shadow = 0, widest = 0, first = 1e-7;
};
PhaseTable CameraPhases(const CameraState& camera, int halfCount = 512);
}
