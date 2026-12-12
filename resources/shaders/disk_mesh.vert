#version 300 es
// Polar annulus vertex shader for Pass 4b-1 (wide smooth k=1 interior, uBandMode=1) and Pass 4b-2 (k=0 interior, uBandMode=0).
// Pre-scales vPh.z for uGeo lookup and pre-combines vKin = (path.x * turnSign, 1 / path.y) to cut fragment varyings and divisions.
layout(location = 0) in vec2 aGrid;    // x: azimuth fraction 0..1, y: radial fraction 0..1
uniform mat3 uView;
uniform vec3 uHole, uHoleX, uHoleY;    // uHoleX aligned with p0 = -uDiskX so az wraps only at aGrid.x = 0 / 1
uniform vec3 uDiskX, uDiskY, uDiskN;
uniform highp sampler2D uPhase;
uniform highp sampler2D uBounds;       // 128 x 2: row 0 = (k0_lo, k0_hi, k1w_lo, k1w_hi)
uniform vec4 uRows;                    // shadow angle, widest look angle, ln(first), 1 / ln(spanR / first)
uniform vec4 uMeshCfg;                 // uBandMode (>0.5 for k1-wide), maxVisibleLook, seamAzStart, seamAzEnd
out vec4 vPh;
out float vFirst;
out float vAz;
out mediump vec3 vKin;                 // momentum (path.x * turnSign), invEnergyGain, impact parameter
const float PI = 3.14159265;
const float TAU = 6.28318531;
const float PHASE_FIRST = 1e-7;
// STARLIGHT_LENS
// A corner past the widest look angle takes the widest row: that ray passes the disk as well, and a mark there
// would interpolate into the orbit of another ray across the cell.
vec4 samplePhase(float look)
{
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
  vec2 ra = uMeshCfg.x > 0.5 ? ba.zw : ba.xy;
  vec2 rb = uMeshCfg.x > 0.5 ? bb.zw : bb.xy;
  vec2 bnd = (ra.y >= ra.x && rb.y >= rb.x) ? mix(ra, rb, bf - float(b0)) : (ra.y >= ra.x ? ra : rb);
  float lo = clamp(bnd.x, 0.0, uMeshCfg.y);
  float hi = clamp(bnd.y, 0.0, uMeshCfg.y);
  if (bnd.y < bnd.x || hi <= lo)
  {
    vPh = vec4(0.0, 0.0, -1.0, 0.0);
    vFirst = first;
    vAz = 0.0;
    vKin = vec3(0.0, 1.0, 0.0);
    float c0 = cos(uRows.x), s0 = sin(uRows.x);
    vec3 clip0 = uView * (c0 * uHole + s0 * e);
    gl_Position = vec4(clip0.xy, 0.0, clip0.z);
    return;
  }
  float sLo = asinh((lo - uRows.x) * 64.0);
  float sHi = asinh((hi - uRows.x) * 64.0);
  float look = uRows.x + sinh(mix(sLo, sHi, aGrid.y)) * (1.0 / 64.0);
  float c = cos(look), s = sin(look);
  vec3 d = c * uHole + s * e;
  vec3 p0 = sin(first) * e - cos(first) * uHole;
  float az0 = atan(dot(p0, uDiskY), dot(p0, uDiskX)) / TAU + 0.5;
  if (aGrid.x < 1e-4) az0 = uMeshCfg.z;
  else if (aGrid.x > 1.0 - 1e-4) az0 = uMeshCfg.w;
  vec4 ph = samplePhase(look);
  if (ph.z >= 0.0) ph.z = ph.z * (255.0 / 256.0) + (0.5 / 256.0);
  vec2 path = arriving(c, s);
  if (path.x < 0.0) ph.z = -1.0;
  vPh = ph;
  vFirst = first;
  vAz = az0;
  float turnSign = dot(cross(e, uHole), uDiskN);
  vKin = path.x >= 0.0 ? vec3(path.x * turnSign, 1.0 / max(path.y, 1e-4), path.x) : vec3(0.0, 1.0, 0.0);
  vec3 clip = uView * d;
  gl_Position = vec4(clip.xy, 0.0, clip.z);
}
