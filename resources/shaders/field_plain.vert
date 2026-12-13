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
  star(uView * away, aTint * (mag * uPass.y), aPlace.xyz, 1.0);
}
