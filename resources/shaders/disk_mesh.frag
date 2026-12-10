#version 300 es
precision highp float;
// Ultra-lean single-crossing k=0 accretion disk fragment shader for Pass 4b (smooth main-disk interior;
// hardware early-stencil rejects all photon-ring and edge pixels already drawn by Pass 4a lens_disk.frag).
// Zero atan2, zero sin/cos, zero pow, zero samplePhase, zero textureGrad, zero discard:
// 1 textureLod(uGeo) + 2 fast isotropic textureLod(uNoise) fetches.
uniform sampler2D uGeo;
uniform sampler2D uNoise;
uniform vec4 uFlow0, uFlow1;
uniform vec4 uSpot[4];
uniform int uSpots;
uniform vec4 uDisk;                    // inner radius, outer radius, noise gain, light scale
uniform vec3 uTint;
uniform vec2 uLevel;                   // disk activity, fade
in vec4 vPh;
in float vFirst;
in float vAz;
in vec2 vPath;
in float vTurn;
out vec4 fragment;
void main()
{
  vec2 du = vec2(dFdx(vAz), dFdy(vAz)) * 4096.0;
  float phi = vPh.x - abs(vPh.y + vFirst);
  float eta = clamp(phi * vPh.w, 0.0, 1.0);
  float u = (vPath.x >= 0.0 && vPh.z >= 0.0 && phi > 0.0)
    ? textureLod(uGeo, vec2(vPh.z, eta) * (255.0 / 256.0) + (0.5 / 256.0), 0.0).r
    : 0.0;
  float uOuter = 1.0 / uDisk.y, uInner = 1.0 / uDisk.x;
  float r = 1.0 / clamp(u, uOuter, uInner);
  float v = (r - uDisk.x) / (uDisk.y - uDisk.x);
  vec2 dv = vec2(dFdx(v), dFdy(v)) * 512.0;
  if (u <= uOuter || u >= uInner)
  {
    fragment = vec4(0.0);
    return;
  }
  // Exact isotropic mip level replaces slow Mali-G52 textureGrad() with full-rate textureLod().
  float lod = 0.5 * log2(max(max(du.x * du.x + dv.x * dv.x, du.y * du.y + dv.y * dv.y), 1.0));
  mediump float turn = float(inversesqrt(r) * u);
  mediump float uScaled = float(u) * 15.608074;  // (1 / 2.63e-4)^(1/3) avoids FP16 underflow of u^3
  mediump float edge = smoothstep(float(uDisk.x), float(uDisk.x + 0.8), float(r))
                     * (1.0 - smoothstep(float(uDisk.y - 6.5), float(uDisk.y), float(r)));
  mediump float light = ((1.0 - sqrt(float(uDisk.x * u))) * (uScaled * uScaled * uScaled)) * edge;
  mediump float shift = (1.0 + turn * float(vPath.x * vTurn))
                      / (sqrt(max(1.0 - 3.0 * float(u), 1e-3)) * max(float(vPath.y), 1e-4));
  mediump float lev = light / (shift * shift * shift);
  mediump float clr = 1.0 - clamp(edge * (0.55 + 0.4 * smoothstep(0.0, 1.2, light)), 0.0, 0.96);
  mediump float a = textureLod(uNoise, vec2(vAz + float(turn) * uFlow0.x + uFlow0.y, v), lod).r;
  mediump float b = textureLod(uNoise, vec2(vAz + float(turn) * uFlow1.x + uFlow1.y, v), lod).r;
  mediump float n = 1.0 + (float(uDisk.z) * (a * a * float(uFlow0.z) + b * b * float(uFlow1.z)) - 1.0) * float(uFlow0.w);
  for (int i = 0; i < uSpots; ++i)
  {
    float across = (fract(vAz - uSpot[i].x + 0.5) - 0.5) * 6.2831853 * uSpot[i].y;
    float along = r - uSpot[i].y;
    n += float(uSpot[i].z) * exp(-float(min((across * across + along * along) * uSpot[i].w, 40.0)));
  }
  mediump float sum = max(lev, 0.0) * (max(n, 0.0) * float(uDisk.w * uLevel.x));
  mediump vec3 rgb = sum > 0.0
    ? (sum * sqrt(min(sum * (1.0 / 2.2), 4.0))) * mix(vec3(uTint), vec3(1.0), clamp(sum * (1.0 / 2.2) - 0.55, 0.0, 1.0))
    : vec3(0.0);
  fragment = vec4(rgb * float(uLevel.y), 1.0 - clr);
}
