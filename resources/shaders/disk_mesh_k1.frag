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
uniform highp vec4 uDiskInv;             // 1/outer, 1/inner, 1/(outer - inner), sqrt(inner)
uniform vec3 uTint;
uniform vec2 uLevel;                     // disk activity, fade
in highp vec4 vPh;
in highp float vFirst;
in highp float vAz;
in mediump vec2 vKin;
out vec4 fragment;
const highp float PI = 3.14159265;
const highp float LOG2E = 1.44269504;

void evalLean(highp float swept, highp float az, highp vec2 du, out highp float lit, out mediump float clr)
{
  lit = 0.0;
  clr = 1.0;
  highp float phi = vPh.x - abs(vPh.y + swept);
  highp float eta = clamp(phi * vPh.w, 0.0, 1.0);
  highp float u = (vKin.y > 0.0 && vPh.z > 0.0 && phi > 0.0)
    ? textureLod(uGeo, vec2(vPh.z, eta * (255.0 / 256.0) + (0.5 / 256.0)), 0.0).r
    : 0.0;
  highp float r = 1.0 / clamp(u, uDiskInv.x, uDiskInv.y);
  highp float v = (r - uDisk.x) * uDiskInv.z;
  highp vec2 dv = vec2(dFdx(v), dFdy(v)) * 512.0;
  if (u <= uDiskInv.x || u >= uDiskInv.y) return;
  highp float lod = 0.5 * log2(max(max(du.x * du.x + dv.x * dv.x, du.y * du.y + dv.y * dv.y), 1.0));
  mediump float um = float(u), rm = float(r);
  mediump float sqrtU = sqrt(um);
  mediump float turn = um * sqrtU;
  mediump float uScaled = um * 15.608074;
  mediump float e0 = clamp((rm - float(uDisk.x)) * 1.25, 0.0, 1.0);
  mediump float e1 = clamp((float(uDisk.y) - rm) * (1.0 / 6.5), 0.0, 1.0);
  mediump float edge = (e0 * e0 * (3.0 - 2.0 * e0)) * (e1 * e1 * (3.0 - 2.0 * e1));
  mediump float light = ((1.0 - float(uDiskInv.w) * sqrtU) * (uScaled * uScaled * uScaled)) * edge;
  highp float shift = max((1.0 + float(turn) * float(vKin.x)) * float(vKin.y) * inversesqrt(max(1.0 - 3.0 * u, 1e-3)), 1e-3);
  highp float lev = min(float(light) / (shift * shift * shift), 60000.0);
  mediump float sL = clamp(light * (1.0 / 1.2), 0.0, 1.0);
  clr = 1.0 - clamp(edge * (0.55 + 0.4 * (sL * sL * (3.0 - 2.0 * sL))), 0.0, 0.96);
  mediump float a = textureLod(uNoise, vec2(az + float(turn) * uFlow0.x + uFlow0.y, v), lod).r;
  mediump float b = textureLod(uNoise, vec2(az + float(turn) * uFlow1.x + uFlow1.y, v), lod).r;
  mediump float n = 1.0 + (float(uDisk.z) * (a * a * float(uFlow0.z) + b * b * float(uFlow1.z)) - 1.0) * float(uFlow0.w);
  for (int i = 0; i < uSpots; ++i)
  {
    highp float along = r - uSpot[i].y;
    highp float d2a = along * along * uSpot[i].w;
    if (d2a < 12.0)
    {
      highp float across = (fract(az - uSpot[i].x + 0.5) - 0.5) * 6.2831853 * uSpot[i].y;
      highp float d2 = d2a + across * across * uSpot[i].w;
      if (d2 < 12.0) n += float(uSpot[i].z) * exp2(float(-d2 * LOG2E));
    }
  }
  lit = max(lev, 0.0) * (max(float(n), 0.0) * uDisk.w * float(uLevel.x));
}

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
