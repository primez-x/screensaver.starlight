#version 300 es
// Projects two tight polar bands around uHole into lens_disk.frag (Pass 4a, writes stencil = 1):
// band 0 = k=1,2 photon rings + shadow rim, band 1 = k=0 inner ISCO edge (spanning neighbor bin slope).
// Outer k=0 edge fades C1-smoothly to zero in Pass 4b disk_mesh.frag and needs no exact band.
layout(location = 0) in vec3 aBand;    // x: azimuth 0..1, y: 0 or 1 across band width, z: band id (0 or 1)
uniform mat3 uView;                    // rows: right / tanX, up / tanY, forward
uniform vec3 uHole, uHoleX, uHoleY;
uniform vec3 uDiskN;
uniform highp sampler2D uBounds;       // 128 x 2: row 0 = dilated mesh bounds, row 1 = raw per-bin (min0, max0, min12, max12)
uniform vec3 uBandPad;                 // pad for k12 band, pad for k0 inner edge band, max visible look angle
out vec2 vNdc;
const float PI = 3.14159265;
const float TAU = 6.28318531;
void main()
{
  vNdc = vec2(0.0);
  float phi = aBand.x * TAU;
  vec3 e = cos(phi) * uHoleX + sin(phi) * uHoleY;
  float ny = dot(uHole, uDiskN), nx = dot(e, uDiskN);
  float first = (abs(ny) + abs(nx) > 1e-9) ? atan(ny, nx) : 0.0;
  first += first <= 0.0 ? PI : 0.0;
  int bin = clamp(int(first * (128.0 / PI)), 0, 127);
  float lo = PI, hi = -1.0;
  if (aBand.z < 0.5)
  {
    for (int d = -1; d <= 1; ++d)
    {
      vec4 b = texelFetch(uBounds, ivec2(clamp(bin + d, 0, 127), 1), 0);
      if (b.w >= b.z) { lo = min(lo, b.z); hi = max(hi, b.w); }
    }
    if (hi >= lo) { lo -= uBandPad.x; hi += uBandPad.x; }
  }
  else
  {
    for (int d = -1; d <= 1; ++d)
    {
      vec4 b = texelFetch(uBounds, ivec2(clamp(bin + d, 0, 127), 1), 0);
      if (b.y >= b.x) { lo = min(lo, b.x); hi = max(hi, b.x); }
    }
    if (hi >= lo) { lo -= uBandPad.y; hi += uBandPad.y; }
  }
  if (hi < lo)
  {
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    return;
  }
  lo = clamp(lo, 0.0, uBandPad.z);
  hi = clamp(hi, 0.0, uBandPad.z);
  float look = mix(lo, hi, aBand.y);
  vec3 d = cos(look) * uHole + sin(look) * e;
  vec3 clip = uView * d;
  gl_Position = vec4(clip.xy, 0.0, clip.z);
}
