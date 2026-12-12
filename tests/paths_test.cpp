// Host checks for the light path tables. Each block names the failure the check guards against.
//
//  - a hovering camera inside the photon sphere takes the outer branch of the critical path, so the
//    shadow shrinks instead of covering more than half of the sky;
//  - a falling camera meets a jump or a NaN at the horizon, or the shadow does not grow toward the centre;
//  - a camera that cannot exist (hovering at or inside the horizon, speed of light) is accepted;
//  - a camera that lets go of a hover does not fall with the stated share of the free-fall speed, does not hover
//    at a share of 0 or fall freely at a share of 1, or falls too slowly to exist inside the horizon;
//  - a far camera loses the small look angles (the sideways part must come from the sine);
//  - the energy gain of a hovering camera depends on the look direction, or a falling camera at the
//    horizon does not see the light from straight behind at half the energy;
//  - a look direction from which no outside light can arrive still returns a path;
//  - the bend table is not monotonic, misses the flat-space limit far from the hole, or holds a NaN;
//  - the orbit table carries wrong markers (escaped 0, lost 2), a wrong first column, or a NaN;
//  - a star image lies inside the shadow or has a negative gain;
//  - the camera phase table misses shadow/widest, holds a NaN, or encodes an invalid bCoord/invPhiScale;
//  - the camera phase table marks a lit ray outside the shadow, so the disk mesh interpolates a wrong orbit;
//  - the baked geodesic texture plus camera phase table disagrees with Orbit(camera) in the accretion disk band;
//  - any value differs from the reference tools/paths.py (tests/paths_golden.h).
#include "Baked.h"
#include "Paths.h"
#include "paths_golden.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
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
bool Near(double a, double b, double relative = 1e-6, double absolute = 1e-9) { return std::fabs(a - b) <= absolute + relative * std::max(std::fabs(a), std::fabs(b)); }
const double Pi = 3.14159265358979323846;
double Degrees(double radians) { return radians * 180 / Pi; }
template <typename F> bool Throws(F call)
{
  try { call(); } catch (const std::invalid_argument&) { return true; }
  return false;
}
float DecodeHalf(uint16_t h)
{
  const uint32_t sign = static_cast<uint32_t>(h & 0x8000u) << 16;
  const uint32_t exp = (h >> 10) & 0x1Fu;
  const uint32_t frac = h & 0x03FFu;
  if (exp == 0)
  {
    const float value = frac ? std::ldexp(static_cast<float>(frac), -24) : 0.0f;
    return (h & 0x8000u) ? -value : value;
  }
  const uint32_t bits = exp == 31 ? (sign | 0x7F800000u | (frac << 13)) : (sign | ((exp + 112u) << 23) | (frac << 13));
  float out = 0.0f;
  std::memcpy(&out, &bits, sizeof(out));
  return out;
}
std::array<float, 4> SamplePhase(const PhaseTable& phases, double look)
{
  if (look >= phases.widest) return {0.0f, 0.0f, -1.0f, 0.0f};
  const int halfN = phases.halfCount;
  const double last = static_cast<double>(halfN - 1);
  int base = 0;
  double pos = 0.0;
  if (look < phases.shadow)
  {
    const double t = 1.0 - std::sqrt(std::max(0.0, 1.0 - look / std::max(phases.shadow, 1e-12)));
    pos = std::clamp(t, 0.0, 1.0) * last;
  }
  else
  {
    const double spanR = std::max(phases.widest - phases.shadow, 2.0 * phases.first);
    const double logFirst = std::log(phases.first);
    const double invLogSpan = 1.0 / (std::log(spanR) - logFirst);
    const double off = std::max(look - phases.shadow, phases.first);
    const double t = std::clamp((std::log(off) - logFirst) * invLogSpan, 0.0, 1.0);
    base = halfN;
    pos = t * last;
  }
  const int i0 = std::min(static_cast<int>(pos), halfN - 2);
  const float f = static_cast<float>(pos - i0);
  const float* a = &phases.data[static_cast<size_t>(base + i0) * 4];
  const float* b = &phases.data[static_cast<size_t>(base + i0 + 1) * 4];
  if (a[2] < 0.0f || b[2] < 0.0f)
  {
    const float* pick = f < 0.5f ? a : b;
    return {pick[0], pick[1], pick[2], pick[3]};
  }
  return {a[0] + f * (b[0] - a[0]), a[1] + f * (b[1] - a[1]), a[2] + f * (b[2] - a[2]), a[3] + f * (b[3] - a[3])};
}
float SampleGeodesic(const std::vector<float>& geo, const std::array<float, 4>& ph, double swept)
{
  if (ph[2] < -1.5f) return 0.5f;
  if (ph[2] < 0.0f) return 0.0f;
  const double phi = ph[0] - std::fabs(ph[1] + swept);
  if (phi <= 0.0) return 0.0f;
  const double eta = std::clamp(phi * ph[3], 0.0, 1.0);
  const double fx = std::clamp(static_cast<double>(ph[2]), 0.0, 1.0) * (baked::GeoWidth - 1);
  const double fy = eta * (baked::GeoHeight - 1);
  const int x0 = std::min(static_cast<int>(fx), baked::GeoWidth - 2);
  const int y0 = std::min(static_cast<int>(fy), baked::GeoHeight - 2);
  const float tx = static_cast<float>(fx - x0), ty = static_cast<float>(fy - y0);
  const float u00 = geo[static_cast<size_t>(y0) * baked::GeoWidth + x0];
  const float u10 = geo[static_cast<size_t>(y0) * baked::GeoWidth + x0 + 1];
  const float u01 = geo[static_cast<size_t>(y0 + 1) * baked::GeoWidth + x0];
  const float u11 = geo[static_cast<size_t>(y0 + 1) * baked::GeoWidth + x0 + 1];
  const float row0 = u00 + tx * (u10 - u00);
  const float row1 = u01 + tx * (u11 - u01);
  return row0 + ty * (row1 - row0);
}
}

int main(int argc, char** argv)
{
  std::vector<float> geo;
  if (argc > 1)
  {
    std::ifstream in(argv[1], std::ios::binary);
    const size_t count = static_cast<size_t>(baked::GeoWidth) * baked::GeoHeight;
    std::vector<uint16_t> raw(count);
    in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(count * sizeof(uint16_t)));
    Check(in.good() && static_cast<size_t>(in.gcount()) == count * sizeof(uint16_t), "geodesic table file cannot be read");
    geo.resize(count);
    for (size_t i = 0; i < count; ++i)
    {
      geo[i] = DecodeHalf(raw[i]);
      Check(std::isfinite(geo[i]) && geo[i] >= 0.0f && geo[i] <= 2.0f, "geodesic table holds a NaN or out-of-range sample");
    }
  }
  // Shadow: known values.
  Check(Near(Degrees(ShadowAngle(Hovering(3.0))), 90.0, 1e-9, 1e-6), "the shadow of a camera that hovers at the photon sphere is not half of the sky");
  Check(Degrees(ShadowAngle(Hovering(2.5))) > 100, "a hovering camera inside the photon sphere takes the outer branch");
  Check(Near(Degrees(ShadowAngle(Hovering(10.0))), Degrees(std::asin(3 * std::sqrt(3.0) * std::sqrt(0.8) / 10)), 1e-9), "the shadow of a far hovering camera is wrong");
  Check(Near(Degrees(ShadowAngle(Moving(2.0, 0))), 180 - 2 * Degrees(std::atan(3 * std::sqrt(3.0) / 2)), 1e-9), "the shadow of a falling camera at the horizon is not 42.1 degrees");
  double before = 0;
  for (double radius : {30.0, 10.0, 3.0, 2.0001, 2.0, 1.9999, 1.0, 0.3, 0.05, 0.001})
  {
    const double shadow = ShadowAngle(Moving(radius, 0));
    Check(std::isfinite(shadow) && shadow > before && shadow < Pi / 2, "the shadow of a falling camera jumps, shrinks or leaves the forward half");
    before = shadow;
  }
  Check(Near(ShadowAngle(Moving(1.9999, 0)), ShadowAngle(Moving(2.0001, 0)), 1e-3), "the shadow jumps at the horizon");
  // Cameras that cannot exist.
  Check(Throws([] { Hovering(2.0); }) && Throws([] { Hovering(1.5); }) && Throws([] { Moving(5.0, 1.0); }), "a camera that cannot exist is accepted");
  // A camera that lets go: the proper radial speed in the frame of free fall, gamma (w - beta), is -share beta.
  for (double radius : {18.0, 6.0, 2.5})
  {
    Check(Falling(radius, 0).w == Hovering(radius).w, "a camera with no share of the fall does not hover");
    for (double share : {0.2, 0.5, 0.9})
    {
      const CameraState camera = Falling(radius, share);
      Check(Near(camera.gamma * (camera.w - camera.beta), -share * camera.beta, 1e-12) && camera.w < camera.beta && camera.w > 0,
            "a camera that lets go does not fall with the stated share of the free-fall speed");
    }
  }
  for (double radius : {30.0, 2.0, 1.0, 0.3}) Check(std::fabs(Falling(radius, 1).w) < 1e-15, "a camera with the full share does not fall freely");
  Check(Throws([] { Falling(1.5, 0.3); }) && Throws([] { Falling(2.0, 0); }) && Throws([] { Falling(5.0, 1.2); }) && Throws([] { Falling(5.0, -0.1); }),
        "a camera that falls too slowly to exist is accepted");
  for (const auto& fall : golden::Falls) Check(Near(Falling(fall[0], fall[1]).w, fall[2], 1e-12, 1e-15), "a camera that lets go differs from the reference");
  // Far camera: small angles keep the impact parameter.
  {
    const CameraState far = Hovering(2e4);
    // At this angle 1 - cos^2 keeps only two digits in double precision; the sine keeps all of them.
    const double alpha = 1e-7;
    Check(Near(Arriving(far, alpha).impact, 2e4 * std::sin(alpha) / std::sqrt(1 - 2 / 2e4), 1e-9, 0), "a far camera loses the small look angles");
  }
  // Energy gain.
  for (double alpha : {0.1, 1.0, 2.0, 3.0})
    Check(Near(Arriving(Hovering(8.0), alpha).gain, 1 / std::sqrt(1 - 2 / 8.0), 1e-12), "the energy gain of a hovering camera depends on the look direction");
  Check(Near(Arriving(Moving(2.0, 0), Pi).gain, 0.5, 1e-12), "a falling camera at the horizon does not see the light from behind at half the energy");
  // No light from deep inside the hole.
  Check(!Arriving(Moving(1.0, 0), 0.2).light && Arriving(Moving(1.0, 0), 2.0).light, "a look direction without outside light returns a path");

  for (const golden::Case& expect : golden::Cases)
  {
    const CameraState camera = expect.w < -1 ? Hovering(expect.radius) : Moving(expect.radius, expect.w);
    Check(Near(ShadowAngle(camera), expect.shadow, 1e-9), "the shadow angle differs from the reference");
    for (int i = 0; i < 6; ++i)
    {
      const Arrival got = Arriving(camera, golden::Alphas[i]);
      Check(got.light == (expect.arriving[i][3] > 0.5), "the light flag differs from the reference");
      if (got.light)
        Check(Near(got.impact, expect.arriving[i][0], 1e-9) && Near(std::clamp(got.slope, -1e300, 1e300), expect.arriving[i][1], 1e-9)
              && Near(got.gain, expect.arriving[i][2], 1e-9), "impact, slope or gain differs from the reference");
    }
    const BendTable bend = Bend(camera, golden::BendCount);
    Check(Near(bend.shadow, expect.shadow, 1e-9), "the bend table holds a wrong shadow angle");
    bool ordered = true, finite = true;
    for (size_t i = 0; i < bend.angle.size(); ++i)
    {
      finite = finite && std::isfinite(bend.angle[i]) && std::isfinite(bend.gain[i]);
      ordered = ordered && (i == 0 || bend.angle[i] >= bend.angle[i - 1] - 1e-4f);
    }
    Check(finite, "the bend table holds a NaN");
    Check(ordered, "the bend table is not monotonic");
    Check(Near(bend.angle.back(), Pi, 1e-6), "light from straight behind the camera is bent");
    for (int i = 0; i < 6; ++i)
      Check(Near(bend.angle[golden::BendAt[i]], expect.bend[i], 2e-5, 2e-5), "the bend table differs from the reference");
    const OrbitTable orbit = Orbit(camera, golden::OrbitRows, golden::OrbitCols);
    Check(Near(orbit.widest, expect.widest, 1e-6), "the widest look angle differs from the reference");
    bool marks = true;
    for (int row = 0; row < orbit.rows; ++row)
      for (int col = 0; col < orbit.cols; ++col)
      {
        const float u = orbit.u[static_cast<size_t>(row) * orbit.cols + col];
        marks = marks && std::isfinite(u) && u >= 0 && u <= 2 && (col > 0 || u == 2.0f || Near(u, std::min(1 / expect.radius, 1.5), 1e-6));
      }
    Check(marks, "the orbit table holds a NaN, a value out of range or a wrong first column");
    for (int i = 0; i < 8; ++i)
      Check(Near(orbit.u[static_cast<size_t>(golden::OrbitAt[i][0]) * orbit.cols + golden::OrbitAt[i][1]], expect.orbit[i], 2e-5, 2e-6), "the orbit table differs from the reference");
    const std::vector<float> images = StarImages(bend, golden::ImageCount);
    bool sane = true;
    for (int i = 0; i < golden::ImageCount; ++i)
      sane = sane && images[i * 4] >= bend.shadow - 1e-6 && images[i * 4 + 2] >= bend.shadow - 1e-6 && images[i * 4 + 1] >= 0 && images[i * 4 + 3] >= 0;
    Check(sane, "a star image lies inside the shadow or has a negative gain");
    for (int i = 0; i < 4; ++i)
    {
      const int at = golden::ImagesAt[i];
      bool same = true;
      for (int k = 0; k < 4; ++k) same = same && Near(images[at * 4 + k], expect.images[i][k], 2e-4, 2e-5);
      for (int k = 0; k < 2; ++k) same = same && Near(images[(golden::ImageCount + at) * 4 + k], expect.images[i][4 + k], 2e-4, 2e-5);
      Check(same, "the star image table differs from the reference");
    }
    const PhaseTable phases = CameraPhases(camera, PhaseHalf);
    Check(Near(phases.shadow, expect.shadow, 1e-9), "the phase table holds a wrong shadow angle");
    Check(Near(phases.widest, expect.widest, 1e-6), "the phase table holds a wrong widest look angle");
    bool phaseValid = phases.data.size() == static_cast<size_t>(2 * phases.halfCount) * 4;
    for (int i = 0; i < 2 * phases.halfCount && phaseValid; ++i)
    {
      const float* row = &phases.data[static_cast<size_t>(i) * 4];
      const bool okFinite = std::isfinite(row[0]) && std::isfinite(row[1]) && std::isfinite(row[2]) && std::isfinite(row[3]);
      const bool okMarker = row[2] == -2.0f || (row[2] >= 0.0f && row[2] < (baked::GeoMaxB + baked::GeoBScale) / baked::GeoMaxB && row[3] > 0.0f);
      phaseValid = okFinite && okMarker;
    }
    Check(phaseValid, "the phase table holds a NaN or invalid bCoord/invPhiScale");
    if (!geo.empty())
    {
      double worstForward = 0.0, worstAll = 0.0;
      int checkedForward = 0, checkedAll = 0;
      const double uMin = 1.0 / baked::DiskOuter;
      const double uMax = 1.0 / PlungeEdge;
      for (int row = 0; row < orbit.rows; ++row)
      {
        const double s = 2.0 * (row * (1.0 / (orbit.rows - 1))) - 1.0;
        const double alpha = std::clamp(orbit.shadow + s * s * s * (s < 0 ? orbit.shadow : orbit.widest - orbit.shadow), 0.0, Pi);
        if (std::fabs(alpha - orbit.shadow) < 2e-3) continue;
        const Arrival ray = Arriving(camera, alpha);
        if (!ray.light || ray.impact > baked::GeoMaxB - 0.5) continue;
        const std::array<float, 4> ph = SamplePhase(phases, alpha);
        for (int col = 1; col < orbit.cols; ++col)
        {
          const float refU = orbit.u[static_cast<size_t>(row) * orbit.cols + col];
          const double swept = orbit.span * (col * (1.0 / (orbit.cols - 1)));
          if (swept > 2.5 * Pi) continue;
          const float gotU = SampleGeodesic(geo, ph, swept);
          if (refU >= uMin && refU <= uMax)
          {
            const double err = static_cast<double>(std::fabs(gotU - refU));
            worstAll = std::max(worstAll, err);
            ++checkedAll;
            if (alpha <= 2.6)
            {
              worstForward = std::max(worstForward, err);
              ++checkedForward;
            }
          }
          else if (refU == 0.0f)
          {
            Check(gotU < 0.015f, "the geodesic lookup returns nonzero u for an escaped ray");
          }
          else if (refU == 2.0f)
          {
            Check(gotU < uMin || gotU > uMax, "the geodesic lookup places a lost ray inside the accretion disk band");
          }
        }
      }
      Check(checkedForward > 0 && worstForward < 1.5e-3, "the geodesic lookup disagrees with Orbit(camera) in the observable accretion disk band");
      Check(checkedAll > 0 && worstAll < 1.0e-2, "the geodesic lookup disagrees with Orbit(camera) near the anti-hole pole");
    }
  }
  // The disk mesh interpolates the phase rows of the cell corners. Outside the shadow the column of every lit ray must be
  // the column of the ray's impact parameter: a mark between two lit rays interpolates into the column of an orbit that the
  // fragment's ray does not follow, and that pixel draws at the full light cap (a far camera at 910 hole masses).
  for (double radius : {8.0, 30.0, 125.0, 910.0, 3e4})
  {
    const CameraState camera = Hovering(radius);
    const PhaseTable phases = CameraPhases(camera, PhaseHalf);
    const double spanR = std::max(phases.widest - phases.shadow, 2.0 * phases.first);
    const double logFirst = std::log(phases.first), logSpan = std::log(spanR) - logFirst;
    bool follows = true;
    for (int j = 0; j < phases.halfCount; ++j)
    {
      const double alpha = j == phases.halfCount - 1 ? phases.widest : phases.shadow + std::exp(logFirst + j * (1.0 / (phases.halfCount - 1)) * logSpan);
      const Arrival ray = Arriving(camera, alpha);
      if (!ray.light) continue;
      const double column = phases.data[static_cast<size_t>(phases.halfCount + j) * 4 + 2];
      const double expect = ray.impact / (ray.impact + baked::GeoBScale) * (baked::GeoMaxB + baked::GeoBScale) / baked::GeoMaxB;
      follows = follows && Near(column, expect, 1e-6);
    }
    Check(follows, "the phase table marks a lit ray outside the shadow: the disk mesh interpolates the mark into a wrong orbit");
  }
  if (failures) std::cerr << failures << " checks failed\n";
  return failures ? 1 : 0;
}
