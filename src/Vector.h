#pragma once
// Vectors of three numbers: 32-bit floats for the renderer, doubles for the camera path.
#include <cmath>
namespace starlight
{
template <typename T> struct Vec
{
  T x = 0, y = 0, z = 0;
  Vec operator+(const Vec& o) const { return {x + o.x, y + o.y, z + o.z}; }
  Vec operator-(const Vec& o) const { return {x - o.x, y - o.y, z - o.z}; }
  Vec operator*(T s) const { return {x * s, y * s, z * s}; }
};
using Vec3 = Vec<float>;
using Vec3d = Vec<double>;
template <typename T> T Dot(const Vec<T>& a, const Vec<T>& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
template <typename T> Vec<T> Cross(const Vec<T>& a, const Vec<T>& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
template <typename T> T Length(const Vec<T>& a) { return std::sqrt(Dot(a, a)); }
template <typename T> Vec<T> Unit(const Vec<T>& a) { return a * (1 / Length(a)); }
inline Vec3 Narrow(const Vec3d& a) { return {static_cast<float>(a.x), static_cast<float>(a.y), static_cast<float>(a.z)}; }
inline Vec3d Wide(const Vec3& a) { return {a.x, a.y, a.z}; }
}
