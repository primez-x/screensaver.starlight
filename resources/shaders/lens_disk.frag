#version 300 es
precision highp float;
// The accretion disk seen from any place outside the disk. A light path stays in the plane through
// the camera, the hole and the pixel. A static camera-independent geodesic texture gives 1 / radius
// from (impact parameter, angle from infinity); a tiny 1D per-frame phase table maps look angle to
// the camera phase on that universal curve.
//
// Light that circles the hole shows the disk again as thin rings at the edge of the shadow, and a far
// disk spans only a few pixels. Where a pixel straddles a thin ring or disk edge, the shader brackets
// the lit sub-interval by FP32 bisection and integrates the disk light with 4-point Gauss-Legendre
// quadrature. Wide interior pixels take one center sample.
uniform sampler2D uGeo;              // static universal geodesic curve (256 x 256 GL_R16F, hardware linear)
uniform highp sampler2D uPhase;      // 1D per-frame camera phase table: (turn, offset, bCoord, invPhiScale)
uniform sampler2D uNoise;
uniform mat3 uCamera;
uniform vec2 uTan;
uniform vec3 uHole;                  // unit direction to the hole
uniform vec3 uDiskX, uDiskY, uDiskN; // disk frame: azimuth runs from X toward Y, the gas turns round N
uniform vec4 uRows;                  // shadow angle, widest look angle, ln(first), 1 / ln(spanR / first)
uniform vec4 uFlow0, uFlow1;         // per flow phase: shear turns, azimuth offset, weight, contrast
uniform vec4 uSpot[4];               // hot spots: azimuth 0..1, radius, gain, 1 / (2 size^2)
uniform int uSpots;
uniform vec4 uDisk;                  // inner radius, outer radius, noise gain, light scale
uniform vec3 uTint;
uniform vec2 uLevel;                 // disk activity, fade
in vec2 vNdc;
out vec4 fragment;
const float PI = 3.14159265;
const float PHASE_FIRST = 1e-7;
const float GL4_X[4] = float[4](-0.86113631, -0.33998104, 0.33998104, 0.86113631);
const float GL4_W[4] = float[4](0.17392742, 0.32607258, 0.32607258, 0.17392742);
// STARLIGHT_LENS
// Interpolated phase entry at look angle `look` from the 1D 32-bit float table.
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
// 1 / radius at swept angle `swept` from a pre-fetched phase entry `ph`.
// Returns 0.5 when trapped inside the shadow / photon sphere, and 0.0 when escaped outside the disk.
float geoUFromPhase(vec4 ph, float swept)
{
  if (ph.z < -1.5) return 0.5;
  if (ph.z < 0.0) return 0.0;
  float phi = ph.x - abs(ph.y + swept);
  if (phi <= 0.0) return 0.0;
  float eta = clamp(phi * ph.w, 0.0, 1.0);
  vec2 uv = vec2(ph.z, eta) * (255.0 / 256.0) + (0.5 / 256.0);
  return textureLod(uGeo, uv, 0.0).r;
}
float geoU(float look, float swept)
{
  return geoUFromPhase(samplePhase(look), swept);
}
// Light of gas of unit brightness on a circular orbit at radius `r`, before the shift of the light: the flux of a
// thin disk with soft edges.
float gasLight(float r, out float edge)
{
  float held = max(r, uDisk.x);
  float flux = r > uDisk.x ? (1.0 - sqrt(uDisk.x / held)) / (held * held * held) / 2.63e-4 : 0.0;
  edge = smoothstep(uDisk.x, uDisk.x + 0.8, r) * (1.0 - smoothstep(uDisk.y - 6.5, uDisk.y, r));
  return flux * edge;
}
// The display curve of the disk, exposed for the inner disk: level^1.5 below the cap, twice the level above.
float exposedFor(float level)
{
  return level * sqrt(min(max(level, 0.0) / 2.2, 4.0));
}
// Gas brightness at one crossing. `u` is the azimuth in turns, `r` the radius, `du` and `dv` the
// screen gradients of the noise coordinates.
float gas(float u, float r, vec2 du, vec2 dv)
{
  float v = (r - uDisk.x) / (uDisk.y - uDisk.x);
  float turn = inversesqrt(r) / r;       // Kepler: angular speed falls as r^-1.5
  float a = textureGrad(uNoise, vec2(u + turn * uFlow0.x + uFlow0.y, v), vec2(du.x, dv.x), vec2(du.y, dv.y)).r;
  float b = textureGrad(uNoise, vec2(u + turn * uFlow1.x + uFlow1.y, v), vec2(du.x, dv.x), vec2(du.y, dv.y)).r;
  float n = 1.0 + (uDisk.z * (a * a * uFlow0.z + b * b * uFlow1.z) - 1.0) * uFlow0.w;
  for (int i = 0; i < uSpots; ++i)
  {
    float across = (fract(u - uSpot[i].x + 0.5) - 0.5) * 6.2831853 * uSpot[i].y;
    float along = r - uSpot[i].y;
    n += uSpot[i].z * exp(-(across * across + along * along) * uSpot[i].w);
  }
  return max(n, 0.0);
}
// The three crossings of the disk plane along the light path of direction `d`, nearest first. `width` is the
// look angle that one pixel spans. Each crossing gives: radius, azimuth in turns, the share of the pixel that lit
// gas covers, two levels of that gas at the camera for unit brightness (the mean of level^1.5 as a level, and the
// mean level), the share of the light from behind that the gas lets pass, and the radial span of the pixel.
void crossings(vec3 d, float look, float width, out float radius[3], out float azimuth[3], out float cover[3], out vec2 level[3], out float clear[3], out float reach[3])
{
  float c = dot(d, uHole);
  vec3 across = d - c * uHole;
  float s = length(across);
  vec2 path = arriving(c, s);
  vec3 e = across / max(s, 1e-9);
  float turnSign = dot(cross(e, uHole), uDiskN);
  // First crossing of the disk plane, as swept angle in (0, pi].
  float first = atan(dot(uHole, uDiskN), dot(e, uDiskN));
  first += first <= 0.0 ? PI : 0.0;
  vec3 p0 = sin(first) * e - cos(first) * uHole;
  float az0 = atan(dot(p0, uDiskY), dot(p0, uDiskX)) / 6.2831853 + 0.5;
  float az1 = fract(az0 + 0.5);
  float lo = max(0.0, look - 0.5 * width);
  float hi = min(PI, look + 0.5 * width);
  // Fetch the 1D camera phase once per pixel for center and both interval endpoints.
  vec4 phMid = samplePhase(look);
  vec4 phLo = samplePhase(lo);
  vec4 phHi = samplePhase(hi);
  float low = 1.0 / (uDisk.y + 1.0), high = 1.0 / (uDisk.x - 0.5);
  float uOuter = 1.0 / uDisk.y, uInner = 1.0 / uDisk.x;
  for (int k = 0; k < 3; ++k)
  {
    float swept = first + float(k) * PI;
    azimuth[k] = (k == 1) ? az1 : az0;
    float uMid = geoUFromPhase(phMid, swept);
    float uLo = geoUFromPhase(phLo, swept);
    float uHi = geoUFromPhase(phHi, swept);
    float uMin = min(uMid, min(uLo, uHi));
    float uMax = max(uMid, max(uLo, uHi));
    float rMid = 1.0 / clamp(uMid, low, high);
    // Quick reject: neither the pixel center nor the endpoints enter the disk band.
    if (uMax <= uOuter || uMin >= uInner)
    {
      radius[k] = rMid;
      cover[k] = 0.0;
      level[k] = vec2(0.0);
      clear[k] = 1.0;
      reach[k] = 0.0;
      continue;
    }
    float rLo = 1.0 / clamp(uLo, low, high);
    float rHi = 1.0 / clamp(uHi, low, high);
    float span = abs(rHi - rLo);
    // Fast single-sample path for wide interior disk pixels spanning less than half a hole mass.
    if (uMin >= uOuter && uMax <= uInner && span < 0.5 && path.x >= 0.0)
    {
      float edge = 0.0;
      float light = gasLight(rMid, edge);
      float held = max(rMid, uDisk.x);
      float momentum = path.x * turnSign;
      float shift = (1.0 + pow(held, -1.5) * momentum) / (sqrt(max(1.0 - 3.0 / held, 1e-3)) * max(path.y, 1e-6));
      radius[k] = rMid;
      cover[k] = 1.0;
      level[k] = vec2(light, light) / (shift * shift * shift);
      clear[k] = 1.0 - clamp(edge * (0.55 + 0.4 * smoothstep(0.0, 1.2, light)), 0.0, 0.96);
      reach[k] = 0.0;
      continue;
    }
    // Thin ring, disk edge, or far disk: exact FP32 bisection + 4-point Gauss-Legendre integration.
    float covered = 0.0, sPlain = 0.0, sPower = 0.0, sRad = 0.0;
    float midAngle = look;
    bool monotone = (uMid >= min(uLo, uHi) - 1e-4) && (uMid <= max(uLo, uHi) + 1e-4) && abs(uHi - uLo) > 1e-6;
    if (monotone)
    {
      bool dec = uLo > uHi;
      float aHiU = dec ? lo : hi, uA = dec ? uLo : uHi;
      float aLoU = dec ? hi : lo, uB = dec ? uHi : uLo;
      float t0 = aHiU;
      if (uA > uInner)
      {
        float x0 = aHiU, x1 = aLoU;
        for (int s = 0; s < 7; ++s)
        {
          float xm = 0.5 * (x0 + x1);
          if (geoU(xm, swept) > uInner) x0 = xm; else x1 = xm;
        }
        t0 = 0.5 * (x0 + x1);
      }
      float t1 = aLoU;
      if (uB < uOuter)
      {
        float x0 = t0, x1 = aLoU;
        for (int s = 0; s < 7; ++s)
        {
          float xm = 0.5 * (x0 + x1);
          if (geoU(xm, swept) >= uOuter) x0 = xm; else x1 = xm;
        }
        t1 = 0.5 * (x0 + x1);
      }
      covered = clamp(abs(t1 - t0) / max(width, 1e-12), 0.0, 1.0);
      if (covered > 1e-6)
      {
        midAngle = 0.5 * (t0 + t1);
        float halfSpan = 0.5 * (t1 - t0);
        for (int g = 0; g < 4; ++g)
        {
          float ug = geoU(midAngle + halfSpan * GL4_X[g], swept);
          if (ug > uOuter && ug < uInner)
          {
            float rg = 1.0 / ug, eg = 0.0;
            float lg = gasLight(rg, eg);
            float pw = lg * sqrt(lg);
            sPlain += GL4_W[g] * lg;
            sPower += GL4_W[g] * pw;
            sRad += GL4_W[g] * pw * rg;
          }
        }
      }
    }
    else
    {
      // Non-monotone fold inside one pixel: 4-point Gauss-Legendre directly over [lo, hi].
      midAngle = 0.5 * (lo + hi);
      float halfSpan = 0.5 * (hi - lo);
      float sHit = 0.0;
      for (int g = 0; g < 4; ++g)
      {
        float ug = geoU(midAngle + halfSpan * GL4_X[g], swept);
        if (ug > uOuter && ug < uInner)
        {
          float rg = 1.0 / ug, eg = 0.0;
          float lg = gasLight(rg, eg);
          float pw = lg * sqrt(lg);
          sHit += GL4_W[g];
          sPlain += GL4_W[g] * lg;
          sPower += GL4_W[g] * pw;
          sRad += GL4_W[g] * pw * rg;
        }
      }
      covered = clamp(sHit, 0.0, 1.0);
      if (sHit > 1e-6)
      {
        float invHit = 1.0 / sHit;
        sPlain *= invHit;
        sPower *= invHit;
        sRad *= invHit;
      }
    }
    if (covered <= 1e-6 || sPower <= 1e-12)
    {
      radius[k] = rMid;
      cover[k] = 0.0;
      level[k] = vec2(0.0);
      clear[k] = 1.0;
      reach[k] = 0.0;
      continue;
    }
    float light = pow(sPower, 2.0 / 3.0);
    float r = clamp(sRad / sPower, uDisk.x, uDisk.y);
    float edge = 0.0;
    gasLight(r, edge);
    vec2 pathUse = path.x >= 0.0 ? path : arriving(cos(midAngle), sin(midAngle));
    float held = max(r, uDisk.x);
    float momentum = max(pathUse.x, 0.0) * turnSign;
    float shift = (1.0 + pow(held, -1.5) * momentum) / (sqrt(max(1.0 - 3.0 / held, 1e-3)) * max(pathUse.y, 1e-6));
    radius[k] = r;
    cover[k] = pathUse.x >= 0.0 ? covered : 0.0;
    level[k] = vec2(light, sPlain) / (shift * shift * shift);
    clear[k] = 1.0 - clamp(edge * (0.55 + 0.4 * smoothstep(0.0, 1.2, light)), 0.0, 0.96);
    reach[k] = smoothstep(0.5, 2.0, span) * span;
  }
}
void main()
{
  vec3 d = normalize(uCamera * vec3(vNdc * uTan, 1.0));
  // The look angle is smooth over the screen, so the screen gradient gives the look angle that one pixel spans.
  float look = atan(length(cross(d, uHole)), dot(d, uHole));
  float width = length(vec2(dFdx(look), dFdy(look)));
  float radius[3], azimuth[3], cover[3], clear[3], reach[3], lit[3];
  vec2 level[3];
  crossings(d, look, width, radius, azimuth, cover, level, clear, reach);
  for (int k = 0; k < 3; ++k)
  {
    // Compute screen derivatives unconditionally so 2x2 quad derivatives stay valid on every pixel.
    float turned = fract(azimuth[k] + 0.5);
    vec2 plain = vec2(dFdx(azimuth[k]), dFdy(azimuth[k])), other = vec2(dFdx(turned), dFdy(turned));
    vec2 du = abs(azimuth[k] - 0.5) < 0.25 ? plain : other;
    vec2 dv = vec2(dFdx(radius[k]), dFdy(radius[k]));
    if (cover[k] <= 0.0)
    {
      lit[k] = 0.0;
      continue;
    }
    dv *= max(1.0, reach[k] / max(length(dv), 1e-6));
    vec2 both = max(level[k], vec2(0.0)) * (gas(azimuth[k], radius[k], du, dv / (uDisk.y - uDisk.x)) * uDisk.w * uLevel.x);
    // The mean of the display curve over the gas in the pixel is at most the curve of the mean of level^1.5 and at
    // most the curve above the cap of the mean level. The smaller of both, turned back into one level.
    float shown = min(both.x * sqrt(both.x) / sqrt(2.2), 2.0 * both.y);
    lit[k] = shown <= 1e-12 ? 0.0 : (shown <= 17.6 ? pow(shown * sqrt(2.2), 2.0 / 3.0) : 0.5 * shown);
  }
  vec3 light = vec3(0.0);
  float through = 0.0;
  float partial = cover[0] * (1.0 - cover[0]) + cover[1] * (1.0 - cover[1]) + cover[2] * (1.0 - cover[2]);
  if (partial < 1e-4)
  {
    // Fast path when all three crossings are binary covered or open (~98% of disk pixels).
    float sum = 0.0, transmit = 1.0;
    for (int k = 0; k < 3; ++k)
    {
      if (cover[k] > 0.5)
      {
        sum += transmit * lit[k];
        transmit *= clear[k];
      }
    }
    if (sum > 0.0) light = exposedFor(sum) * mix(uTint, vec3(1.0), clamp(sum / 2.2 - 0.55, 0.0, 1.0));
    through = transmit;
  }
  else
  {
    // A crossing covers a partial share of the pixel. Add the eight cases with individual display curves.
    for (int which = 0; which < 8; ++which)
    {
      float share = 1.0, sum = 0.0, transmit = 1.0;
      for (int k = 0; k < 3; ++k)
      {
        bool on = ((which >> k) & 1) == 1;
        share *= on ? cover[k] : 1.0 - cover[k];
        if (on)
        {
          sum += transmit * lit[k];
          transmit *= clear[k];
        }
      }
      if (share > 1e-6)
      {
        light += share * exposedFor(sum) * mix(uTint, vec3(1.0), clamp(sum / 2.2 - 0.55, 0.0, 1.0));
        through += share * transmit;
      }
    }
  }
  fragment = vec4(light * uLevel.y, 1.0 - through);
}
