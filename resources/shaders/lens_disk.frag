#version 300 es
precision highp float;
// The accretion disk seen from any place outside the disk. A light path stays in the plane through
// the camera, the hole and the pixel. The orbit table gives 1 / radius along that path by the angle
// swept round the hole; the disk plane cuts the path every half turn.
uniform highp sampler2D uOrbit;      // x: swept angle, y: look angle from the hole direction (cubic spacing round the shadow edge)
uniform sampler2D uNoise;
uniform mat3 uCamera;
uniform vec2 uTan;
uniform vec3 uHole;                  // unit direction to the hole
uniform vec3 uDiskX, uDiskY, uDiskN; // disk frame: azimuth runs from X toward Y, the gas turns round N
uniform vec4 uRows;                  // shadow angle, widest look angle in the table, 1 / largest swept angle
uniform vec4 uFlow0, uFlow1;         // per flow phase: shear turns, azimuth offset, weight, contrast
uniform vec4 uSpot[4];               // hot spots: azimuth 0..1, radius, gain, 1 / (2 size^2)
uniform int uSpots;
uniform vec4 uDisk;                  // inner radius, outer radius, noise gain, light scale
uniform vec3 uTint;
uniform vec2 uLevel;                 // disk activity, fade
in vec2 vNdc;
out vec4 fragment;
const float PI = 3.14159265;
// The camera near the hole: radius, speed of free fall past a hovering observer, radial speed of the
// camera against free fall (outward positive; equal to the second value for a hovering camera), and the
// Lorentz factor of that speed. Free fall from rest at infinity is a frame that stays regular at the horizon.
uniform vec4 uFrame;
// Light that arrives from a look direction with cosine `c` and sine `s` against the hole direction:
// impact parameter (x), energy gain of the camera against a far observer (y). x is negative where no
// light from outside arrives.
vec2 arriving(float c, float s)
{
  float away = (-c - uFrame.z) / (1.0 + uFrame.z * c);      // outward part of the look direction in free fall
  float side = s / (uFrame.w * (1.0 + uFrame.z * c));       // sideways part; from the sine, so small angles keep full precision
  float energy = 1.0 + uFrame.y * away;
  if (energy <= 1e-6) return vec2(-1.0, 0.0);
  return vec2(uFrame.x * side, uFrame.w * (1.0 + uFrame.z * away)) / energy;
}
// 1 / radius along a light path, from the orbit table. The table is a 32-bit float texture; the boxes
// do not filter that format, so the shader blends the four nearest entries.
float pathRadius(float swept, float row)
{
  ivec2 last = textureSize(uOrbit, 0) - 1;
  vec2 place = clamp(vec2(swept * uRows.z, row), 0.0, 1.0) * vec2(last);
  ivec2 cell = min(ivec2(place), last - 1);
  vec2 f = place - vec2(cell);
  float low = mix(texelFetch(uOrbit, cell, 0).r, texelFetch(uOrbit, cell + ivec2(1, 0), 0).r, f.x);
  float high = mix(texelFetch(uOrbit, cell + ivec2(0, 1), 0).r, texelFetch(uOrbit, cell + ivec2(1, 1), 0).r, f.x);
  return mix(low, high, f.y);
}
// Gas brightness at one crossing. `u` is the azimuth in turns, `r` the radius, `du` and `dv` the
// screen gradients of the noise coordinates.
float gas(float u, float r, vec2 du, vec2 dv)
{
  float v = (r - uDisk.x) / (uDisk.y - uDisk.x);
  float turn = inversesqrt(r) / r;       // Kepler: angular speed falls as r^-1.5
  float a = textureGrad(uNoise, vec2(u + turn * uFlow0.x + uFlow0.y, v), vec2(du.x, dv.x), vec2(du.y, dv.y)).r;
  float b = textureGrad(uNoise, vec2(u + turn * uFlow1.x + uFlow1.y, v), vec2(du.x, dv.x), vec2(du.y, dv.y)).r;
  float n = 1.0 + (uDisk.z * (a * a * uFlow0.z + b * b * uFlow1.z) - 1.0) * uFlow0.w;
  for (int i = 0; i < uSpots; ++i)
  {
    float across = (fract(u - uSpot[i].x + 0.5) - 0.5) * 6.2831853 * uSpot[i].y;
    float along = r - uSpot[i].y;
    n += uSpot[i].z * exp(-(across * across + along * along) * uSpot[i].w);
  }
  return max(n, 0.0);
}
// The three crossings of the disk plane along the light path of direction `d`, nearest first:
// radius, azimuth in turns, and the light that reaches the camera from gas of unit brightness.
// Returns the share of the light from behind the disk that passes all three crossings.
float crossings(vec3 d, out float radius[3], out float azimuth[3], out float weight[3])
{
  float c = dot(d, uHole);
  vec3 across = d - c * uHole;
  float s = length(across);
  vec2 path = arriving(c, s);
  float impact = path.x;
  vec3 e = across / max(s, 1e-9);
  // Table row: cubic spacing puts most rows next to the shadow edge.
  float look = atan(s, c);
  float offset = look - uRows.x;
  float row = 0.5 + 0.5 * sign(offset) * pow(abs(offset) / (offset < 0.0 ? uRows.x : uRows.y - uRows.x), 1.0 / 3.0);
  // First crossing of the disk plane, as swept angle in (0, pi].
  float first = atan(dot(uHole, uDiskN), dot(e, uDiskN));
  first += first <= 0.0 ? PI : 0.0;
  // Angular momentum of the light about the disk axis, per unit energy.
  float momentum = impact * dot(cross(e, uHole), uDiskN);
  float inside = look < uRows.y && impact >= 0.0 ? 1.0 : 0.0;
  float transmit = 1.0;
  for (int k = 0; k < 3; ++k)
  {
    float swept = first + float(k) * PI;
    float u = pathRadius(swept, row);
    float hit = inside * step(1.0 / (uDisk.y + 1.0), u) * step(u, 1.0 / (uDisk.x - 0.5));
    float r = 1.0 / clamp(u, 1.0 / (uDisk.y + 1.0), 1.0 / (uDisk.x - 0.5)), held = max(r, uDisk.x);
    vec3 p = sin(swept) * e - cos(swept) * uHole;
    radius[k] = r;
    azimuth[k] = atan(dot(p, uDiskY), dot(p, uDiskX)) / 6.2831853 + 0.5;
    float flux = r > uDisk.x ? (1.0 - sqrt(uDisk.x / held)) / (held * held * held) / 2.63e-4 : 0.0;
    float edge = smoothstep(uDisk.x, uDisk.x + 0.8, r) * (1.0 - smoothstep(uDisk.y - 6.5, uDisk.y, r));
    float light = flux * edge * hit;
    // Doppler and gravity shift of gas on a circular orbit, seen by the camera; the light scales with the third power.
    float shift = (1.0 + pow(held, -1.5) * momentum) / (sqrt(max(1.0 - 3.0 / held, 1e-3)) * max(path.y, 1e-6));
    weight[k] = transmit * light / (shift * shift * shift);
    transmit *= 1.0 - clamp(edge * (0.55 + 0.4 * smoothstep(0.0, 1.2, light)), 0.0, 0.96) * hit;
  }
  return transmit;
}
void main()
{
  vec3 d = normalize(uCamera * vec3(vNdc * uTan, 1.0));
  float radius[3], azimuth[3], weight[3];
  float transmit = crossings(d, radius, azimuth, weight);
  float level = 0.0;
  for (int k = 0; k < 3; ++k)
  {
    // The azimuth wraps at 0 and 1; a second copy wraps at 0.5. Each pixel takes the gradient of the
    // copy that does not wrap near that pixel.
    float turned = fract(azimuth[k] + 0.5);
    vec2 plain = vec2(dFdx(azimuth[k]), dFdy(azimuth[k])), other = vec2(dFdx(turned), dFdy(turned));
    vec2 du = abs(azimuth[k] - 0.5) < 0.25 ? plain : other;
    vec2 dv = vec2(dFdx(radius[k]), dFdy(radius[k])) / (uDisk.y - uDisk.x);
    level += weight[k] * gas(azimuth[k], radius[k], du, dv);
  }
  level *= uDisk.w * uLevel.x;
  // Exposed for the inner disk; the hottest gas turns white.
  float exposed = level * sqrt(min(level / 2.2, 4.0));
  vec3 light = exposed * mix(uTint, vec3(1.0), clamp(level / 2.2 - 0.55, 0.0, 1.0));
  fragment = vec4(light * uLevel.y, 1.0 - transmit);
}
