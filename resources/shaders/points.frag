#version 300 es
precision mediump float;
in highp vec3 vLight;
in float vRadius;
in float vInvCore;
in highp float vPeak;
out vec4 fragment;
void main()
{
  // Telescope point spread: a sharp core and two faint halos. Discard sprite corners outside the point circle.
  vec2 q = (gl_PointCoord * 2.0 - 1.0) * vRadius;
  float r2 = dot(q, q);
  if (r2 > vRadius * vRadius) discard;
  highp float spread = exp(-r2 * vInvCore);
  if (vPeak > 0.004) spread += 0.0018 * exp(-r2 * (1.0 / 9.68));
  if (vPeak > 0.25) spread += 3.1e-5 * exp(-r2 * (1.0 / 98.0));
  fragment = vec4(vLight * spread, 1.0);
}
