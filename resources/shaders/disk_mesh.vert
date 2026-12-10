#version 300 es
// Polar annulus vertex shader for Pass 4b (smooth k=0 interior accretion disk, early-stencil NOTEQUAL 1).
// Evaluates atan2, sin/cos, arriving(), and samplePhase() once per mesh vertex (12k vertices) instead of
// per pixel (730k pixels), with log-biased radial spacing near the shadow edge for smooth vPh interpolation.
layout(location = 0) in vec2 aGrid;    // x: azimuth fraction 0..1, y: radial fraction 0..1
uniform mat3 uView;
uniform vec3 uHole, uHoleX, uHoleY;    // uHoleX aligned with p0 = -uDiskX so az wraps only at aGrid.x = 0 / 1
uniform vec3 uDiskX, uDiskY, uDiskN;
uniform highp sampler2D uPhase;
uniform highp sampler2D uBounds;       // 128 x 1 per-azimuth unpadded look bounds: (min0, max0, min12, max12)
uniform vec4 uRows;                    // shadow angle, widest look angle, ln(first), 1 / ln(spanR / first)
uniform vec4 uMeshCfg;                 // unused, maxVisibleLook, seamAzStart, seamAzEnd
out vec4 vPh;
out float vFirst;
out float vAz;
out vec2 vPath;
out float vTurn;
const float PI = 3.14159265;
const float TAU = 6.28318531;
const float PHASE_FIRST = 1e-7;
// STARLIGHT_LENS
vec4 samplePhase(float look)
{
  if (look >= uRows.y) return vec4(0.0, 0.0, -1.0, 0.0);
  int halfN = textureSize(uPhase, 0).x / 2;
  float last = float(halfN - 1);
  int base = 0;
  float pos = 0.0;
  if (look < uRows.x)
  {
    float t = 1.0 - sqrt(max(0.0, 1.0 - look / max(uRows.x, 1e-12)));
    pos = clamp(t, 0.0, 1.0) * last;
  }
  else
  {
    float off = max(look - uRows.x, PHASE_FIRST);
    float t = clamp((log(off) - uRows.z) * uRows.w, 0.0, 1.0);
    base = halfN;
    pos = t * last;
  }
  int i0 = min(int(pos), halfN - 2);
  float f = pos - float(i0);
  vec4 a = texelFetch(uPhase, ivec2(base + i0, 0), 0);
  vec4 b = texelFetch(uPhase, ivec2(base + i0 + 1, 0), 0);
  if (a.z < 0.0 || b.z < 0.0) return f < 0.5 ? a : b;
  return mix(a, b, f);
}
void main()
{
  float phi = aGrid.x * TAU;
  vec3 e = cos(phi) * uHoleX + sin(phi) * uHoleY;
  float ny = dot(uHole, uDiskN), nx = dot(e, uDiskN);
  float first = (abs(ny) + abs(nx) > 1e-9) ? atan(ny, nx) : 0.0;
  first += first <= 0.0 ? PI : 0.0;
  float bf = clamp(first * (127.0 / PI), 0.0, 127.0);
  int b0 = min(int(bf), 126);
  vec4 ba = texelFetch(uBounds, ivec2(b0, 0), 0);
  vec4 bb = texelFetch(uBounds, ivec2(b0 + 1, 0), 0);
  vec4 bnd = (ba.y >= ba.x && bb.y >= bb.x) ? mix(ba, bb, bf - float(b0)) : (ba.y >= ba.x ? ba : bb);
  float lo = clamp(bnd.x, 0.0, uMeshCfg.y);
  float hi = clamp(bnd.y, 0.0, uMeshCfg.y);
  if (bnd.y < bnd.x || hi <= lo)
  {
    vPh = vec4(0.0, 0.0, -1.0, 0.0);
    vFirst = first;
    vAz = 0.0;
    vPath = vec2(-1.0, 1.0);
    vTurn = 0.0;
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    return;
  }
  // Smooth asinh radial spacing centered at uRows.x matches uPhase log curvature outside the shadow
  // and stays continuous across columns when foreground lo crosses uRows.x (eliminates sheared-column seams).
  float sLo = asinh((lo - uRows.x) * 64.0);
  float sHi = asinh((hi - uRows.x) * 64.0);
  float look = uRows.x + sinh(mix(sLo, sHi, aGrid.y)) * (1.0 / 64.0);
  float c = cos(look), s = sin(look);
  vec3 d = c * uHole + s * e;
  vec3 p0 = sin(first) * e - cos(first) * uHole;
  float az0 = atan(dot(p0, uDiskY), dot(p0, uDiskX)) / TAU + 0.5;
  if (aGrid.x < 1e-4) az0 = uMeshCfg.z;
  else if (aGrid.x > 1.0 - 1e-4) az0 = uMeshCfg.w;
  vPh = samplePhase(look);
  vFirst = first;
  vAz = az0;
  vPath = arriving(c, s);
  vTurn = dot(cross(e, uHole), uDiskN);
  vec3 clip = uView * d;
  gl_Position = vec4(clip.xy, 0.0, clip.z);
}
