#version 300 es
precision highp float;
uniform sampler2D uOrder0, uOrder1, uExtra, uNoise;
uniform vec4 uFlow0, uFlow1;           // per flow phase: shear turns, azimuth offset, weight, contrast
uniform vec4 uSpot[4];                 // hot spots: azimuth 0..1, radius, gain, 1 / (2 size^2)
uniform int uSpots;
uniform vec4 uDisk;                    // inner radius, 1 / (outer - inner), noise gain, glow scale
uniform vec3 uTint, uJetTint;
uniform vec3 uLevel;                   // disk activity, jet base light, fade
in vec2 vUv;
out vec4 fragment;
// STARLIGHT_COMMON
// Gas brightness at one crossing of the disk. `u` is the azimuth in turns, `r` the radius,
// `du` and `dv` the screen gradients of the noise coordinates.
float gas(float u, float r, vec2 du, vec2 dv)
{
  float v = (r - uDisk.x) * uDisk.y;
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
void main()
{
  vec4 m0 = texture(uOrder0, vUv), m1 = texture(uOrder1, vUv), extra = texture(uExtra, vUv);
  // The azimuth map has two copies with different branch cuts. Each half of the image uses the
  // copy whose cut is on the other half; the second crossing mirrors the choice.
  bool right = vUv.x > 0.5;
  vec2 dx = dFdx(m0.xy), dy = dFdy(m0.xy), ex = dFdx(m1.xy), ey = dFdy(m1.xy);
  vec2 dr0 = vec2(dFdx(m0.z), dFdy(m0.z)) * uDisk.y, dr1 = vec2(dFdx(m1.z), dFdy(m1.z)) * uDisk.y;
  float level = 0.0;
  // Most of the quad holds only glow: the gas shading runs where a crossing carries light.
  if (m0.w > 2e-4)
    level += m0.w * (right ? gas(m0.x, m0.z, vec2(dx.x, dy.x), dr0) : gas(m0.y - 0.5, m0.z, vec2(dx.y, dy.y), dr0));
  if (m1.w > 2e-4)
    level += m1.w * (right ? gas(m1.y - 0.5, m1.z, vec2(ex.y, ey.y), dr1) : gas(m1.x, m1.z, vec2(ex.x, ey.x), dr1));
  level *= uLevel.x;
  // Exposed for the inner disk; the hottest gas turns white.
  float exposed = level * sqrt(min(level / 2.2, 4.0));
  vec3 light = exposed * mix(uTint, vec3(1.0), clamp(level / 2.2 - 0.55, 0.0, 1.0));
  vec2 glow = extra.gb * extra.gb * (uDisk.w * uLevel.x);
  light += glow.x * uTint + glow.y + uJetTint * (extra.a * extra.a * uLevel.y);
  fragment = vec4(display(1.0 - exp(-light)) * uLevel.z, 1.0 - sqrt(extra.r));
}
