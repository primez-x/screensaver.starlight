#include "Paths.h"
#include "Baked.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace starlight
{
namespace
{
constexpr double Pi = 3.14159265358979323846;
const double Critical = 3 * std::sqrt(3.0);        // impact parameter of the path that circles the hole
// Symmetric elliptic integral of the first kind R_F(x, y, z) to double precision.
double CarlsonRF(double x, double y, double z)
{
  for (int i = 0; i < 24; ++i)
  {
    const double sx = std::sqrt(x), sy = std::sqrt(y), sz = std::sqrt(z);
    const double lam = sx * sy + sy * sz + sz * sx;
    x = 0.25 * (x + lam);
    y = 0.25 * (y + lam);
    z = 0.25 * (z + lam);
    const double ave = (x + y + z) / 3.0;
    const double dx = (ave - x) / ave, dy = (ave - y) / ave, dz = (ave - z) / ave;
    if (std::max({std::fabs(dx), std::fabs(dy), std::fabs(dz)}) < 1e-3)
    {
      const double e2 = dx * dy - dz * dz;
      const double e3 = dx * dy * dz;
      return (1.0 - e2 / 10.0 + e3 / 14.0 + e2 * e2 / 24.0 - 3.0 * e2 * e3 / 44.0) / std::sqrt(ave);
    }
  }
  return 1.0 / std::sqrt((x + y + z) / 3.0);
}
// Real roots u1 < 0 < u2 < 1/3 < u3 < 1/2 of 2 u^3 - u^2 + 1/b^2 = 0 for b > Critical.
void ScatterRoots(double b, double& u1, double& u2, double& u3)
{
  const double c = 1.0 / (b * b);
  if (c < 1e-4)
  {
    u2 = 1.0 / b + c;
    for (int i = 0; i < 4; ++i)
      u2 -= (2.0 * u2 * u2 * u2 - u2 * u2 + c) / (6.0 * u2 * u2 - 2.0 * u2);
  }
  else
  {
    const double psi = std::acos(std::clamp(1.0 - 54.0 * c, -1.0, 1.0)) / 3.0;
    u2 = 1.0 / 6.0 - std::cos(psi + Pi / 3.0) / 3.0;
    for (int i = 0; i < 2; ++i)
    {
      const double df = 6.0 * u2 * u2 - 2.0 * u2;
      if (std::fabs(df) > 1e-15) u2 -= (2.0 * u2 * u2 * u2 - u2 * u2 + c) / df;
    }
  }
  const double q = 0.5 - u2;
  u3 = 0.5 * (q + std::sqrt(std::max(0.0, q * (q + 4.0 * u2))));
  u1 = -(u2 * q) / u3;
}
// Integral from u to u2 of dt / sqrt(2 t^3 - t^2 + 1/b^2) for 0 <= u <= u2.
double PhiScatterTurn(double u1, double u2, double u3, double u)
{
  if (u >= u2) return 0.0;
  return std::sqrt(2.0 * (u2 - u)) * CarlsonRF((u3 - u2) * (u2 - u1), (u3 - u) * (u2 - u1), (u - u1) * (u3 - u2));
}
// Integral from 0 to u of dt / sqrt(2 t^3 - t^2 + 1/b^2) for 0 < b < Critical.
double PhiPlunge(double b, double u)
{
  if (u <= 0.0) return 0.0;
  if (b < 1e-9) return b * u;
  const double c = 1.0 / (b * b);
  const double psi = std::acosh(std::max(1.0, 54.0 * c - 1.0)) / 3.0;
  double u1 = 1.0 / 6.0 - std::cosh(psi) / 3.0;
  for (int i = 0; i < 3; ++i)
    u1 -= (2.0 * u1 * u1 * u1 - u1 * u1 + c) / (6.0 * u1 * u1 - 2.0 * u1);
  const double p = 0.25 - 0.5 * u1;
  const double q2 = (6.0 * u1 + 1.0) * (2.0 * u1 - 1.0) / 16.0;
  const double H = std::sqrt(u1 * (3.0 * u1 - 1.0));
  const double oneMinusM = q2 / (2.0 * H * (H + p - u1));
  const auto ellipF = [&](double s)
  {
    const double sinA = 2.0 * std::sqrt(H * s) / (H + s);
    const double cosA = (H - s) / (H + s);
    const double cos2 = cosA * cosA;
    const double acute = sinA * CarlsonRF(cos2, cos2 + oneMinusM * sinA * sinA, 1.0);
    return s <= H ? acute : 2.0 * CarlsonRF(0.0, oneMinusM, 1.0) - acute;
  };
  return (ellipF(u - u1) - ellipF(-u1)) / std::sqrt(2.0 * H);
}
// Swept angle from infinity (u = 0) to u along the incoming leg, smooth across Critical.
double PhiFromInfinity(double b, double u)
{
  if (u <= 0.0) return 0.0;
  if (b < 1e-9) return b * u;
  if (b > Critical + 1e-12)
  {
    double u1, u2, u3;
    ScatterRoots(b, u1, u2, u3);
    return PhiScatterTurn(u1, u2, u3, 0.0) - PhiScatterTurn(u1, u2, u3, std::min(u, u2));
  }
  if (b < Critical - 1e-12) return PhiPlunge(b, u);
  if (u >= 1.0 / 3.0) return 1e9;
  const double s0 = std::sqrt(1.0 / 3.0), s = std::sqrt(2.0 * u + 1.0 / 3.0);
  return std::log(((1.0 + s) * (1.0 - s0)) / ((1.0 - s) * (1.0 + s0)));
}
// One step of u'' = 3 u^2 - u (u = 1 / radius, by swept angle), fourth-order Runge-Kutta.
void Step(double& u, double& v, double h)
{
  const auto f = [](double x) { return 3 * x * x - x; };
  const double k1u = v, k1v = f(u);
  const double k2u = v + 0.5 * h * k1v, k2v = f(u + 0.5 * h * k1u);
  const double k3u = v + 0.5 * h * k2v, k3v = f(u + 0.5 * h * k2u);
  const double k4u = v + h * k3v, k4v = f(u + h * k3u);
  u += h / 6 * (k1u + 2 * k2u + 2 * k3u + k4u);
  v += h / 6 * (k1v + 2 * k2v + 2 * k3v + k4v);
}
// A smaller step deep in the hole, where the path equation is stiff.
double StepFor(double radius, double h) { return std::min(h, 0.04 / std::sqrt(3 / radius + 1)); }
// Image angle of entry `index` of a bend table.
double ImageAngle(double shadow, double first, int index, int count)
{
  if (index == count - 1) return Pi;
  return shadow + std::exp(std::log(first) + index * (1.0 / (count - 1)) * (std::log(Pi - shadow) - std::log(first)));
}
// Largest look angle at which a path can still come within `reach` of the hole; pi for a camera inside that radius.
double WidestAngle(const CameraState& camera, double shadow, double reach)
{
  if (camera.radius <= reach + 1) return Pi;
  if (Arriving(camera, Pi / 2).impact <= reach) return Pi;
  const double tangent = std::acos(std::clamp((camera.beta - camera.w) / (1.0 - camera.beta * camera.w), -1.0, 1.0));
  double low = shadow, high = std::min(Pi / 2, tangent);
  for (int i = 0; i < 64; ++i)
  {
    const double mid = 0.5 * (low + high);
    if (Arriving(camera, mid).impact < reach)
      low = mid;
    else
      high = mid;
  }
  return 0.5 * (low + high);
}
}

CameraState Moving(double radius, double w)
{
  if (!(radius > 0) || !(std::fabs(w) < 1)) throw std::invalid_argument("no camera can move at that radius and speed");
  return {radius, std::sqrt(2 / radius), w, 1 / std::sqrt(1 - w * w)};
}

CameraState Hovering(double radius)
{
  if (!(radius > 2)) throw std::invalid_argument("no camera can hover at or inside the horizon");
  return Moving(radius, std::sqrt(2 / radius));
}

CameraState Falling(double radius, double share)
{
  if (!(radius > 0) || !(share >= 0 && share <= 1)) throw std::invalid_argument("no camera can fall with that share of the free-fall speed");
  if (share == 1.0) return Moving(radius, 0.0);
  // In the frame of free fall the proper radial speed of the camera is gamma (w - beta). That speed is -share beta.
  const double beta = std::sqrt(2 / radius), fall = share * beta, root = 1 - beta * beta + fall * fall;
  if (!(root >= 0)) throw std::invalid_argument("no camera can fall that slowly inside the horizon");
  return Moving(radius, (beta - fall * std::sqrt(root)) / (1 + fall * fall));
}

Arrival Arriving(const CameraState& camera, double alpha)
{
  const double awayCamera = -std::cos(alpha);                                  // outward part of the look direction
  const double away = (awayCamera - camera.w) / (1 - camera.w * awayCamera);   // the same part in free fall (aberration)
  // The sideways part comes from the sine, so small look angles keep full precision.
  const double side = std::sin(alpha) / (camera.gamma * (1 - camera.w * awayCamera));
  const double energy = 1 + camera.beta * away;                                // energy far away / energy in free fall
  const bool light = energy > 1e-9;
  const double safe = light ? energy : 1.0;
  return {camera.radius * side / safe, -(away + camera.beta) / (camera.radius * std::max(side, 1e-300)),
          camera.gamma * (1 + camera.w * away) / safe, light};
}

double ShadowAngle(const CameraState& camera)
{
  // Impact parameter minus the critical value, times the positive energy factor; angle from the outward direction.
  const auto f = [&](double angle) { return camera.radius * std::sin(angle) - Critical * (1 + camera.beta * std::cos(angle)); };
  double low = 0, high;
  if (camera.beta < 1)
  {
    // The look direction whose path touches a circle round the hole splits the two branches.
    const double tangent = std::acos(-camera.beta);
    if (camera.radius > 3)
      low = tangent, high = Pi;
    else
      high = tangent;
  }
  else
    high = std::acos(-1 / camera.beta);
  const bool rising = f(high) > f(low);
  for (int i = 0; i < 58; ++i)
  {
    const double middle = 0.5 * (low + high);
    if ((f(middle) > 0) == rising)
      high = middle;
    else
      low = middle;
  }
  const double critical = 0.5 * (low + high);
  const double cosine = (std::cos(critical) + camera.w) / (1 + camera.w * std::cos(critical));
  return Pi - std::acos(std::clamp(cosine, -1.0, 1.0));
}

BendTable Bend(const CameraState& camera, int count)
{
  BendTable table;
  table.shadow = ShadowAngle(camera);
  table.angle.resize(count);
  table.gain.resize(count);
  const double limit = Pi + 4 * Pi;                  // paths that wind more than two turns all read the same
  const double uCam = 1.0 / camera.radius;
  for (int i = 0; i < count; ++i)
  {
    const Arrival ray = Arriving(camera, ImageAngle(table.shadow, table.first, i, count));
    double escape = limit;
    if (ray.light)
    {
      if (ray.impact <= Critical)
      {
        if (ray.slope < 0.0)
          escape = ray.impact < 1e-9 ? 0.0 : std::min(PhiPlunge(ray.impact, uCam), limit);
      }
      else if (uCam < 1.0 / 3.0)
      {
        double u1, u2, u3;
        ScatterRoots(ray.impact, u1, u2, u3);
        const double turn = PhiScatterTurn(u1, u2, u3, 0.0);
        const double toTurn = PhiScatterTurn(u1, u2, u3, uCam);
        escape = std::min(ray.slope < 0.0 ? turn - toTurn : turn + toTurn, limit);
      }
    }
    table.angle[i] = Pi - escape;
    table.gain[i] = ray.gain;
  }
  return table;
}

std::vector<float> StarImages(const BendTable& bend, int count)
{
  const int size = static_cast<int>(bend.angle.size());
  const double lowest = *std::min_element(bend.angle.begin(), bend.angle.end());
  std::vector<double> alpha, beta, gain;
  for (int i = 0; i < size; ++i)
    if ((i == 0 || bend.angle[i] - bend.angle[i - 1] > 1e-9) && bend.angle[i] > lowest + 1e-6)
    {
      alpha.push_back(ImageAngle(bend.shadow, bend.first, i, size));
      beta.push_back(bend.angle[i]);
      gain.push_back(bend.gain[i]);
    }
  // d alpha / d beta by second-order differences on the uneven grid.
  const int kept = static_cast<int>(alpha.size());
  std::vector<double> slope(kept);
  for (int i = 0; i < kept; ++i)
  {
    if (i == 0 || i == kept - 1)
    {
      const int a = i == 0 ? 0 : kept - 2;
      slope[i] = (alpha[a + 1] - alpha[a]) / (beta[a + 1] - beta[a]);
      continue;
    }
    const double before = beta[i] - beta[i - 1], after = beta[i + 1] - beta[i];
    slope[i] = (before * before * alpha[i + 1] - after * after * alpha[i - 1] + (after * after - before * before) * alpha[i]) / (before * after * (before + after));
  }
  const double cap = 60;
  std::vector<float> images(static_cast<size_t>(2) * count * 4, 0.0f);
  // Linear monotone cursor scans replace 12,288 binary searches: target = +source rises, target = -source falls.
  size_t hiPos = 1;
  size_t hiNeg = kept > 1 ? static_cast<size_t>(kept - 1) : 0;
  const auto sampleAt = [&](double target, size_t& cursor, bool rising, double& outAlpha, double& outGain, double& outSlope)
  {
    if (target <= beta.front())
    {
      outAlpha = alpha.front(), outGain = gain.front(), outSlope = slope.front();
      return;
    }
    if (target >= beta.back())
    {
      outAlpha = alpha.back(), outGain = gain.back(), outSlope = slope.back();
      return;
    }
    if (rising)
      while (cursor + 1 < static_cast<size_t>(kept) && beta[cursor] <= target) ++cursor;
    else
      while (cursor > 1 && beta[cursor - 1] > target) --cursor;
    const double t = (target - beta[cursor - 1]) / (beta[cursor] - beta[cursor - 1]);
    outAlpha = alpha[cursor - 1] + t * (alpha[cursor] - alpha[cursor - 1]);
    outGain = gain[cursor - 1] + t * (gain[cursor] - gain[cursor - 1]);
    outSlope = slope[cursor - 1] + t * (slope[cursor] - slope[cursor - 1]);
  };
  for (int i = 0; i < count; ++i)
  {
    const double t = i * (1.0 / (count - 1)), source = Pi * t * t;
    const double sinSrc = std::max(std::sin(source), 1e-6);
    for (int second = 0; second < 2; ++second)
    {
      double image = 0.0, energy = 0.0, sl = 0.0;
      sampleAt(second ? -source : source, second ? hiNeg : hiPos, second == 0, image, energy, sl);
      const double area = std::fabs(std::sin(image) / sinSrc * sl);
      images[i * 4 + second * 2] = static_cast<float>(image);
      images[i * 4 + second * 2 + 1] = static_cast<float>(std::min(area * energy * energy * energy * energy, cap));
      images[(count + i) * 4 + second] = static_cast<float>(energy);
    }
  }
  images[1] = images[3] = static_cast<float>(cap);
  return images;
}

OrbitTable Orbit(const CameraState& camera, int rows, int cols)
{
  OrbitTable table;
  table.rows = rows, table.cols = cols;
  table.shadow = ShadowAngle(camera);
  table.widest = WidestAngle(camera, table.shadow, 40.0);
  table.span = 3.05 * Pi;
  table.u.resize(static_cast<size_t>(rows) * cols);
  const double column = table.span / (cols - 1);
  const int sub = std::max(2, static_cast<int>(std::ceil(column / StepFor(camera.radius, column / 2))));
  const double h = column / sub;
  for (int row = 0; row < rows; ++row)
  {
    const double s = 2 * (row * (1.0 / (rows - 1))) - 1;
    const double alpha = std::clamp(table.shadow + s * s * s * (s < 0 ? table.shadow : table.widest - table.shadow), 0.0, Pi);
    const Arrival ray = Arriving(camera, alpha);
    double u = 1 / camera.radius, v = ray.slope;
    int flying = ray.light ? 0 : 1;                   // 0 flying, 1 lost, 2 escaped
    float* out = &table.u[static_cast<size_t>(row) * cols];
    out[0] = ray.light ? static_cast<float>(std::min(u, 1.5)) : 2.0f;
    for (int col = 1; col < cols; ++col)
    {
      for (int n = 0; n < sub && flying == 0; ++n)
      {
        Step(u, v, h);
        if (!std::isfinite(u) || !std::isfinite(v) || (v > 0 && !(u < 1.0 / 3)))
          flying = 1;                                 // inward inside the photon sphere: no way out
        else if (u <= 0)
          flying = 2;
      }
      out[col] = flying == 1 ? 2.0f : flying == 2 ? 0.0f : static_cast<float>(std::min(u, 1.5));
    }
  }
  return table;
}

PhaseTable CameraPhases(const CameraState& camera, int halfCount)
{
  PhaseTable table;
  table.halfCount = halfCount;
  table.shadow = ShadowAngle(camera);
  table.widest = WidestAngle(camera, table.shadow, 40.0);
  table.data.resize(static_cast<size_t>(2 * halfCount) * 4, 0.0f);
  const double uCam = 1.0 / camera.radius;
  const double spanR = std::max(table.widest - table.shadow, 2.0 * table.first);
  const double logFirst = std::log(table.first), logSpan = std::log(spanR) - logFirst;
  const double maxB = baked::GeoMaxB, scaleB = baked::GeoBScale;
  const double invNormB = (maxB + scaleB) / maxB;
  const double phiAmp = baked::GeoPhiAmp, phiSoft = baked::GeoPhiSoft;
  for (int idx = 0; idx < 2 * halfCount; ++idx)
  {
    double alpha = 0.0;
    if (idx < halfCount)
    {
      const double t = idx * (1.0 / (halfCount - 1));
      alpha = idx == halfCount - 1 ? std::max(0.0, table.shadow - 1e-9) : table.shadow * (1.0 - (1.0 - t) * (1.0 - t));
    }
    else
    {
      const int j = idx - halfCount;
      alpha = j == halfCount - 1 ? table.widest : table.shadow + std::exp(logFirst + j * (1.0 / (halfCount - 1)) * logSpan);
    }
    const Arrival ray = Arriving(camera, alpha);
    float* out = &table.data[static_cast<size_t>(idx) * 4];
    // bCoord = -2 marks trapped / lost inside the shadow (u = 0.5). Past GeoMaxB the column runs on above 1: the
    // lookup clamps to the edge column, whose orbit stays outside the disk, and the disk mesh, which interpolates
    // the rows of the mesh corners, never meets a mark between two lit rays.
    if (!ray.light)
    {
      out[0] = 0.0f, out[1] = 0.0f, out[2] = -2.0f, out[3] = 0.0f;
      continue;
    }
    const double b = ray.impact;
    const double xi = (b / (b + scaleB)) * invNormB;
    const double invPs = 1.0 / std::max(phiAmp * b / std::sqrt(b * b + phiSoft), 1e-6);
    if (b > Critical + 1e-12)
    {
      if (uCam >= 1.0 / 3.0)
      {
        out[0] = 0.0f, out[1] = 0.0f, out[2] = -2.0f, out[3] = 0.0f;
        continue;
      }
      double u1, u2, u3;
      ScatterRoots(b, u1, u2, u3);
      const double turn = PhiScatterTurn(u1, u2, u3, 0.0);
      const double pc = turn - PhiScatterTurn(u1, u2, u3, std::min(uCam, u2));
      out[0] = static_cast<float>(ray.slope < 0.0 ? pc : turn);
      out[1] = static_cast<float>(ray.slope < 0.0 ? 0.0 : pc - turn);
      out[2] = static_cast<float>(xi);
      out[3] = static_cast<float>(invPs);
    }
    else if (ray.slope < 0.0)
    {
      const double pc = PhiFromInfinity(b, uCam);
      out[0] = static_cast<float>(pc);
      out[1] = 0.0f;
      out[2] = static_cast<float>(xi);
      out[3] = static_cast<float>(invPs);
    }
    else if (uCam >= 1.0 / PlungeEdge)
    {
      out[0] = 0.0f, out[1] = 0.0f, out[2] = -2.0f, out[3] = 0.0f;
    }
    else
    {
      const double pc = PhiFromInfinity(b, uCam);
      out[0] = 16.0f;
      out[1] = static_cast<float>(pc - 16.0);
      out[2] = static_cast<float>(xi);
      out[3] = static_cast<float>(invPs);
    }
  }
  return table;
}
}
