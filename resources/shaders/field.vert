#version 300 es
// Star field near a black hole: uImages is indexed by sin(theta / 2) = sqrt(0.5 - 0.5 * c) and stores
// (cosA, +-sinA, gain, energy) per pass row, eliminating all atan(), sin(), cos(), and row-1 fetches per star.
layout(location = 0) in vec4 aPlace;   // position in parsecs (sky axes, the Sun at the origin), peak light at 10 parsecs
layout(location = 1) in vec3 aTint;    // linear RGB colour, largest channel 1
uniform vec3 uEye;                     // camera place in parsecs
uniform vec3 uCap;                     // largest light before the hole bends that light: star, cluster, cluster count
uniform vec2 uHide;                    // row of a star that gives way to a disc, share of that star that the disc draws
uniform vec4 uHoverShift;              // xyz: precomputed shift multiplier for hovering camera; w > 0.5 when hovering
uniform highp sampler2D uImages;       // row 0: (cosPri, +sinPri, priGain, priEnergy); row 1: (cosSec, -sinSec, secGain, secEnergy)
// STARLIGHT_LENS
// STARLIGHT_POINT
void main()
{
  vec3 away = aPlace.xyz - uEye;
  float range2 = max(dot(away, away), 1e-8);
  float mag = min(aPlace.w * 100.0 / range2, gl_VertexID < int(uCap.z) ? uCap.y : uCap.x);
  if (gl_VertexID == int(uHide.x)) mag *= 1.0 - uHide.y;
  float seen = max(uSeen, 1.5e-4);
  if (uPass.w > 0.5)
  {
    float invR = inversesqrt(range2);
    vec3 dir = away * invR;
    float c = clamp(dot(dir, uHole), -1.0, 1.0);
    vec3 across = dir - c * uHole;
    float s = length(across);
    int last = textureSize(uImages, 0).x - 1;
    float at = sqrt(atan(s, c) * (1.0 / 3.14159265)) * float(last);
    int index = int(at);
    int next = min(index + 1, last);
    int passRow = uPass.x > 0.5 ? 1 : 0;
    vec4 row = mix(texelFetch(uImages, ivec2(index, passRow), 0), texelFetch(uImages, ivec2(next, passRow), 0), at - float(index));
    float peak = mag * (row.z * uPass.y);
    if (peak <= seen)
    {
      vLight = vec3(0.0); vRad2 = 0.0; vInvCoreLog2 = 1.0; vPeak = 0.0;
      gl_Position = vec4(2.0, 2.0, 2.0, 1.0); gl_PointSize = 1.0;
      return;
    }
    vec3 d = s > 1e-6 ? row.x * uHole + row.y * (across / s) : (row.x >= 0.0 ? uHole : -uHole);
    vec3 clip = uView * d;
    if (clip.z <= 0.0 || abs(clip.x) > clip.z * 1.25 || abs(clip.y) > clip.z * 1.25)
    {
      vLight = vec3(0.0); vRad2 = 0.0; vInvCoreLog2 = 1.0; vPeak = 0.0;
      gl_Position = vec4(2.0, 2.0, 2.0, 1.0); gl_PointSize = 1.0;
      return;
    }
    vec3 light;
    if (uHoverShift.w > 0.5)
    {
      vec3 t = aTint * uHoverShift.xyz;
      light = t * (peak / max(max(t.r, max(t.g, t.b)), 1e-9));
    }
    else
      light = shifted(aTint * mag, row.w) * (row.z * uPass.y);
    float invSeen = peak * (1.0 / seen);
    float logInv = log2(invSeen) * 0.69314718;
    float reach = 0.5 * logInv;
    if (peak > 0.08) reach = max(reach, 9.68 * (logInv - 6.3199686));
    if (peak > 4.5) reach = max(reach, 98.0 * (logInv - 10.381482));
    float rad = max(sqrt(max(reach, 0.0)) + 0.05, 0.55);
    vRad2 = rad * rad;
    vInvCoreLog2 = 2.88539008;
    vPeak = peak;
    vLight = light;
    gl_Position = vec4(clip.xy, 0.0, clip.z);
    gl_PointSize = 2.0 * rad * uPixel;
    return;
  }
  else if (uPass.x > 0.5)
  {
    vLight = vec3(0.0); vRad2 = 0.0; vInvCoreLog2 = 1.0; vPeak = 0.0;
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0); gl_PointSize = 1.0;
    return;
  }
  place(away * inversesqrt(range2), aTint * (mag * uPass.y), 0.0);
}
