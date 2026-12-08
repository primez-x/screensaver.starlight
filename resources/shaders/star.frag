#version 300 es
precision highp float;
in vec3 vLight;
in float vRadius;
in float vCore;
out vec4 fragment;
// STARLIGHT_COMMON
void main()
{
  // Telescope point spread: a sharp core and two faint halos. Radius in 1080p pixels.
  vec2 q = (gl_PointCoord * 2.0 - 1.0) * vRadius;
  float r2 = dot(q, q);
  float spread = exp(-r2 / vCore) + 0.0018 * exp(-r2 / 9.68) + 3.1e-5 * exp(-r2 / 98.0);
  fragment = vec4(display(1.0 - exp(-vLight * spread)), 1.0);
}
