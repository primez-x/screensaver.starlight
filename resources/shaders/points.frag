#version 300 es
precision mediump float;
in highp vec3 vLight;
in float vRad2;
in float vInvCoreLog2;
in highp float vPeak;
out vec4 fragment;
void main()
{
  // Telescope point spread: a sharp core and two faint halos. Early return without discard avoids Mali late-ZS penalty.
  vec2 pc = gl_PointCoord * 2.0 - 1.0;
  float d2 = dot(pc, pc);
  if (d2 > 1.0)
  {
    fragment = vec4(0.0);
    return;
  }
  float r2 = d2 * vRad2;
  float spread = exp2(-r2 * vInvCoreLog2);
  if (vPeak > 0.004) spread += 0.0018 * exp2(-r2 * (1.44269504 / 9.68));
  if (vPeak > 0.25) spread += 3.1e-5 * exp2(-r2 * (1.44269504 / 98.0));
  fragment = vec4(vLight * spread, 1.0);
}
