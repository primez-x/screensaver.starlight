#include "Paths.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace starlight
{
namespace
{
constexpr double Pi = 3.14159265358979323846;
const double Critical = 3 * std::sqrt(3.0);        // impact parameter of the path that circles the hole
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
// Linear interpolation of y(x) at `at`; x rises; values outside the range take the end value.
double Interpolate(double at, const std::vector<double>& x, const std::vector<double>& y)
{
  if (at <= x.front()) return y.front();
  if (at >= x.back()) return y.back();
  const size_t high = std::upper_bound(x.begin(), x.end(), at) - x.begin();
  const double t = (at - x[high - 1]) / (x[high] - x[high - 1]);
  return y[high - 1] + t * (y[high] - y[high - 1]);
}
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
  const int count = 20000;
  std::vector<double> alpha(count), impact(count);
  for (int i = 0; i < count; ++i)
  {
    alpha[i] = shadow + i * ((Pi / 2 - shadow) / (count - 1));
    impact[i] = Arriving(camera, alpha[i]).impact;
  }
  return impact.back() > reach ? Interpolate(reach, impact, alpha) : Pi;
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
  for (int i = 0; i < 200; ++i)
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
  const double h = StepFor(camera.radius, 0.004);
  for (int i = 0; i < count; ++i)
  {
    const Arrival ray = Arriving(camera, ImageAngle(table.shadow, table.first, i, count));
    double u = 1 / camera.radius, v = ray.slope, escape = limit;
    if (ray.light)
    {
      if (v < 0 && u < -2 * h * v)
        escape = u / -v;                               // straight away from the hole: escapes inside the first step
      else
        for (double swept = 0; swept < limit; swept += h)
        {
          double nu = u, nv = v;
          Step(nu, nv, h);
          if (nu <= 0)
          {
            escape = swept + h * u / (u - nu);
            break;
          }
          if ((nv > 0 && nu > 1.0 / 3) || !std::isfinite(nu) || !std::isfinite(nv)) break;   // inward inside the photon sphere: no way out
          u = nu, v = nv;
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
  for (int i = 0; i < count; ++i)
  {
    const double t = i * (1.0 / (count - 1)), source = Pi * t * t;
    for (int second = 0; second < 2; ++second)
    {
      const double target = second ? -source : source;
      const double image = Interpolate(target, beta, alpha), energy = Interpolate(target, beta, gain);
      const double area = std::fabs(std::sin(image) / std::max(std::sin(source), 1e-6) * Interpolate(target, beta, slope));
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
}
