#version 300 es
// Unlensed star field when no black hole is active: homogeneous clip projection skips inversesqrt(range2).
layout(location = 0) in vec4 aPlace;   // position in parsecs (sky axes, the Sun at the origin), peak light at 10 parsecs
layout(location = 1) in vec3 aTint;    // linear RGB colour, largest channel 1
uniform vec3 uEye;                     // camera place in parsecs
uniform vec3 uCap;                     // largest light: of a star, of a cluster member; count of members
uniform vec2 uHide;                    // row of a star that gives way to a disc, share drawn by the disc
// STARLIGHT_POINT
void main()
{
  vec3 away = aPlace.xyz - uEye;
  float range2 = max(dot(away, away), 1e-8);
  float mag = min(aPlace.w * 100.0 / range2, gl_VertexID < int(uCap.z) ? uCap.y : uCap.x);
  if (gl_VertexID == int(uHide.x)) mag *= 1.0 - uHide.y;
  float peak = mag * uPass.y;
  float seen = max(uSeen, 1.5e-4);
  vec3 clip = uView * away;
  if (peak <= seen || clip.z <= 0.0 || abs(clip.x) > clip.z * 1.25 || abs(clip.y) > clip.z * 1.25)
  {
    vLight = vec3(0.0);
    vRad2 = 0.0;
    vInvCoreLog2 = 1.0;
    vPeak = 0.0;
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    gl_PointSize = 1.0;
    return;
  }
  float invSeen = peak * (1.0 / seen);
  float logInv = log2(invSeen) * 0.69314718;
  float reach = 0.5 * logInv;
  if (peak > 0.08) reach = max(reach, 9.68 * (logInv - 6.3199686));
  if (peak > 4.5) reach = max(reach, 98.0 * (logInv - 10.381482));
  float rad = max(sqrt(max(reach, 0.0)) + 0.05, 0.55);
  vRad2 = rad * rad;
  vInvCoreLog2 = 2.88539008;           // 1.44269504 / 0.5 (soft == 0)
  vPeak = peak;
  vLight = aTint * peak;
  gl_Position = vec4(clip.xy, 0.0, clip.z);
  gl_PointSize = 2.0 * rad * uPixel;
}
