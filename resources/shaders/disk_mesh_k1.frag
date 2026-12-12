#version 300 es
precision mediump float;
// Lean two-crossing (k=0 + k=1) accretion disk fragment shader for Pass 4b-1: zero discard keeps hardware
// early-stencil enabled on Mali-G52, and uDiskInv + shared sqrt(u) cut per-pixel divisions in half.
uniform highp sampler2D uGeo;
uniform sampler2D uNoise;
uniform highp vec4 uFlow0, uFlow1;
uniform highp vec4 uSpot[4];
uniform int uSpots;
uniform highp vec4 uDisk;                // inner radius, outer radius, noise gain, light scale
uniform highp vec4 uDiskInv;             // 1/outer, 1/plunge edge, 1/(outer - inner), sqrt(inner)
uniform vec3 uTint;
uniform vec2 uLevel;                     // disk activity, fade
in highp vec4 vPh;
in highp float vFirst;
in highp float vAz;
in mediump vec3 vKin;
out vec4 fragment;
const highp float LOG2E = 1.44269504;

// STARLIGHT_GAS
// STARLIGHT_DISK_CROSSING
const highp float PI = 3.14159265;
void main()
{
  highp vec2 du = vec2(dFdx(vAz), dFdy(vAz)) * 4096.0;
  highp float lit0, lit1;
  mediump float clr0, clr1;
  evalLean(vFirst, vAz, du, lit0, clr0);
  evalLean(vFirst + PI, fract(vAz + 0.5), du, lit1, clr1);
  highp float sum = lit0 + float(clr0) * lit1;
  mediump float through = clr0 * clr1;
  highp vec3 rgb = sum > 0.0
    ? min((sum * sqrt(min(sum * (1.0 / 2.2), 4.0))) * mix(vec3(uTint), vec3(1.0), clamp(sum * (1.0 / 2.2) - 0.55, 0.0, 1.0)), vec3(60000.0))
    : vec3(0.0);
  fragment = vec4(rgb * float(uLevel.y), 1.0 - through);
}
