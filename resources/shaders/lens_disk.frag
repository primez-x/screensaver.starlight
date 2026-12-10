#version 300 es
precision highp float;
// Compact low-register accretion disk shader for Pass 4a (photon rings & inner edge; ~2-4% of screen).
// Uses single-instance crossing & 8-case loops to avoid 3x register explosion on Mali-G52, linear phase
// interpolation on same-side pixels (eliminates ~100 texelFetch(uPhase) calls per photon-ring pixel),
// isotropic textureLod(uNoise), and 5-step bisection + 4-pt GL4 quadrature.
uniform sampler2D uGeo;              // static universal geodesic curve (256 x 256 GL_R16F, hardware linear)
uniform highp sampler2D uPhase;      // 1D per-frame camera phase table: (turn, offset, bCoord, invPhiScale)
uniform sampler2D uNoise;
uniform mat3 uCamera;
uniform vec2 uTan;
uniform vec3 uHole;                  // unit direction to the hole
uniform vec3 uDiskX, uDiskY, uDiskN; // disk frame: azimuth runs from X toward Y, the gas turns round N
uniform vec4 uRows;                  // shadow angle, widest look angle, ln(first), 1 / ln(spanR / first)
uniform vec3 uWidestK;               // conservative max look angle for crossings k = 0, 1, 2
uniform vec4 uFlow0, uFlow1;         // per flow phase: shear turns, azimuth offset, weight, contrast
uniform vec4 uSpot[4];               // hot spots: azimuth 0..1, radius, gain, 1 / (2 size^2)
uniform int uSpots;
uniform vec4 uDisk;                  // inner radius, outer radius, noise gain, light scale
uniform vec3 uTint;
uniform vec2 uLevel;                 // disk activity, fade
uniform vec2 uInvSize;               // 2 / sceneWidth, 2 / sceneHeight (exact NDC from gl_FragCoord for polar bands)
in vec2 vNdc;
out vec4 fragment;
const float PI = 3.14159265;
const float LOG2E = 1.44269504;
const float PHASE_FIRST = 1e-7;
const float GL4_X[4] = float[4](-0.86113631, -0.33998104, 0.33998104, 0.86113631);
const float GL4_W[4] = float[4](0.17392742, 0.32607258, 0.32607258, 0.17392742);
const float GL2_X[2] = float[2](-0.57735027, 0.57735027);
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
// Interpolates uPhase without extra texelFetch(uPhase) calls whenever [lo, hi] stays on one side of uRows.x:
// mode 2 = log-linear outside shadow (exact on photon rings right down to uRows.x + 1e-7),
// mode 1 = linear inside shadow, mode 0 = exact samplePhase fallback on the 1-px shadow boundary row.
float geoUInterp(float look, float lo, float invW, float logLo, float invLogW, vec4 phLo, vec4 phHi, int mode, float swept)
{
  vec4 ph;
  if (mode == 2)
  {
    float t = clamp((log(max(look - uRows.x, PHASE_FIRST)) - logLo) * invLogW, 0.0, 1.0);
    ph = mix(phLo, phHi, t);
  }
  else if (mode == 1)
    ph = mix(phLo, phHi, clamp((look - lo) * invW, 0.0, 1.0));
  else
    ph = samplePhase(look);
  return geoUFromPhase(ph, swept);
}
float gasLight(float r, out float edge)
{
  float held = max(r, uDisk.x);
  float flux = r > uDisk.x ? (1.0 - sqrt(uDisk.x / held)) / (held * held * held) * (1.0 / 2.63e-4) : 0.0;
  edge = smoothstep(uDisk.x, uDisk.x + 0.8, r) * (1.0 - smoothstep(uDisk.y - 6.5, uDisk.y, r));
  return flux * edge;
}
float exposedFor(float level)
{
  return level * sqrt(min(max(level, 0.0) * (1.0 / 2.2), 4.0));
}
mediump float gas(float u, float r, vec2 du, vec2 dv)
{
  float v = (r - uDisk.x) / (uDisk.y - uDisk.x);
  float turn = inversesqrt(r) / r;
  vec2 duPx = du * 4096.0, dvPx = dv * 512.0;
  float lod = 0.5 * log2(max(max(duPx.x * duPx.x + dvPx.x * dvPx.x, duPx.y * duPx.y + dvPx.y * dvPx.y), 1.0));
  mediump float a = textureLod(uNoise, vec2(u + turn * uFlow0.x + uFlow0.y, v), lod).r;
  mediump float b = textureLod(uNoise, vec2(u + turn * uFlow1.x + uFlow1.y, v), lod).r;
  mediump float n = 1.0 + (float(uDisk.z) * (a * a * float(uFlow0.z) + b * b * float(uFlow1.z)) - 1.0) * float(uFlow0.w);
  for (int i = 0; i < uSpots; ++i)
  {
    float along = r - uSpot[i].y;
    float d2a = along * along * uSpot[i].w;
    if (d2a < 12.0)
    {
      float across = (fract(u - uSpot[i].x + 0.5) - 0.5) * 6.2831853 * uSpot[i].y;
      float d2 = d2a + across * across * uSpot[i].w;
      if (d2 < 12.0) n += float(uSpot[i].z) * exp2(-float(d2 * LOG2E));
    }
  }
  return max(n, 0.0);
}
// Evaluates one disk crossing. Returns (cover, lit, clear).
vec3 evalCrossing(int order, float swept, float az, vec2 du, vec2 gradLook, float look, float width, float lo, float hi,
                  float logLo, float invLogW, int interpMode, vec4 phMid, vec4 phLo, vec4 phHi, vec2 path, float turnSign)
{
  float uOuter = 1.0 / uDisk.y, uInner = 1.0 / uDisk.x;
  float uMid = geoUFromPhase(phMid, swept);
  float uLo = geoUFromPhase(phLo, swept);
  float uHi = geoUFromPhase(phHi, swept);
  float uMin = min(uMid, min(uLo, uHi));
  float uMax = max(uMid, max(uLo, uHi));
  if (uMax <= uOuter || uMin >= uInner) return vec3(0.0, 0.0, 1.0);
  float low = 1.0 / (uDisk.y + 1.0), high = 1.0 / (uDisk.x - 0.5);
  float rMid = 1.0 / clamp(uMid, low, high);
  float rLo = 1.0 / clamp(uLo, low, high);
  float rHi = 1.0 / clamp(uHi, low, high);
  float span = abs(rHi - rLo);
  float cov = 0.0, clr = 1.0, reach = 0.0, rad = rMid;
  vec2 lev = vec2(0.0);
  if (uMin >= uOuter && uMax <= uInner && span < 0.5 && path.x >= 0.0)
  {
    float edge = 0.0;
    float light = gasLight(rMid, edge);
    float held = max(rMid, uDisk.x);
    float momentum = path.x * turnSign;
    float shift = (1.0 + (inversesqrt(held) / held) * momentum) / (sqrt(max(1.0 - 3.0 / held, 1e-3)) * max(path.y, 1e-6));
    cov = 1.0;
    lev = vec2(light, light) / (shift * shift * shift);
    clr = 1.0 - clamp(edge * (0.55 + 0.4 * smoothstep(0.0, 1.2, light)), 0.0, 0.96);
  }
  else
  {
    float invW = 1.0 / max(hi - lo, 1e-12);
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
        for (int s = 0; s < 4; ++s)
        {
          float xm = 0.5 * (x0 + x1);
          if (geoUInterp(xm, lo, invW, logLo, invLogW, phLo, phHi, interpMode, swept) > uInner) x0 = xm; else x1 = xm;
        }
        t0 = 0.5 * (x0 + x1);
      }
      float t1 = aLoU;
      if (uB < uOuter)
      {
        float x0 = t0, x1 = aLoU;
        for (int s = 0; s < 4; ++s)
        {
          float xm = 0.5 * (x0 + x1);
          if (geoUInterp(xm, lo, invW, logLo, invLogW, phLo, phHi, interpMode, swept) >= uOuter) x0 = xm; else x1 = xm;
        }
        t1 = 0.5 * (x0 + x1);
      }
      covered = clamp(abs(t1 - t0) / max(width, 1e-12), 0.0, 1.0);
      if (covered > 1e-6)
      {
        midAngle = 0.5 * (t0 + t1);
        float halfSpan = 0.5 * (t1 - t0);
        if (order > 0)
        {
          for (int g = 0; g < 2; ++g)
          {
            float ug = geoUInterp(midAngle + halfSpan * GL2_X[g], lo, invW, logLo, invLogW, phLo, phHi, interpMode, swept);
            if (ug > uOuter && ug < uInner)
            {
              float rg = 1.0 / ug, eg = 0.0;
              float lg = gasLight(rg, eg);
              float pw = lg * sqrt(lg);
              sPlain += 0.5 * lg;
              sPower += 0.5 * pw;
              sRad += 0.5 * pw * rg;
            }
          }
        }
        else
        {
          for (int g = 0; g < 4; ++g)
          {
            float ug = geoUInterp(midAngle + halfSpan * GL4_X[g], lo, invW, logLo, invLogW, phLo, phHi, interpMode, swept);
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
    }
    else
    {
      midAngle = 0.5 * (lo + hi);
      float halfSpan = 0.5 * (hi - lo);
      float sHit = 0.0;
      for (int g = 0; g < 4; ++g)
      {
        float ug = geoUInterp(midAngle + halfSpan * GL4_X[g], lo, invW, logLo, invLogW, phLo, phHi, interpMode, swept);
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
    if (covered <= 1e-6 || sPower <= 1e-12) return vec3(0.0, 0.0, 1.0);
    float light = exp2(0.66666667 * log2(sPower));
    rad = clamp(sRad / sPower, uDisk.x, uDisk.y);
    float edge = 0.0;
    gasLight(rad, edge);
    vec2 pathUse = path.x >= 0.0 ? path : arriving(cos(midAngle), sin(midAngle));
    float held = max(rad, uDisk.x);
    float momentum = max(pathUse.x, 0.0) * turnSign;
    float shift = (1.0 + (inversesqrt(held) / held) * momentum) / (sqrt(max(1.0 - 3.0 / held, 1e-3)) * max(pathUse.y, 1e-6));
    cov = pathUse.x >= 0.0 ? covered : 0.0;
    lev = vec2(light, sPlain) / (shift * shift * shift);
    clr = 1.0 - clamp(edge * (0.55 + 0.4 * smoothstep(0.0, 1.2, light)), 0.0, 0.96);
    reach = smoothstep(0.5, 2.0, span) * span;
  }
  if (cov <= 0.0) return vec3(0.0, 0.0, 1.0);
  // Analytic radial screen gradient from gradLook and radial span across one pixel (no per-crossing dFdx/dFdy).
  vec2 dv = gradLook * ((rHi - rLo) / max(width, 1e-6));
  dv *= max(1.0, reach / max(length(dv), 1e-6));
  vec2 both = max(lev, vec2(0.0)) * (float(gas(az, rad, du, dv / (uDisk.y - uDisk.x))) * uDisk.w * uLevel.x);
  float shown = min(both.x * sqrt(both.x) * (1.0 / 1.4832397), 2.0 * both.y);
  float lit = shown <= 1e-12 ? 0.0 : (shown <= 17.6 ? exp2(0.66666667 * log2(shown * 1.4832397)) : 0.5 * shown);
  return vec3(cov, lit, clr);
}
void main()
{
  vec2 ndc = uInvSize.x > 0.0 ? (gl_FragCoord.xy * uInvSize - 1.0) : vNdc;
  vec3 d = normalize(uCamera * vec3(ndc * uTan, 1.0));
  float c = dot(d, uHole);
  vec3 across = d - c * uHole;
  float s = length(across);
  float look = atan(s, c);
  vec2 gradLook = vec2(dFdx(look), dFdy(look));
  float width = length(gradLook);
  vec3 e = across / max(s, 1e-9);
  float first = atan(dot(uHole, uDiskN), dot(e, uDiskN));
  first += first <= 0.0 ? PI : 0.0;
  vec3 p0 = sin(first) * e - cos(first) * uHole;
  float az0 = atan(dot(p0, uDiskY), dot(p0, uDiskX)) / 6.2831853 + 0.5;
  // Compute azimuth screen gradient once unconditionally before any early returns.
  float turned = fract(az0 + 0.5);
  vec2 plain = vec2(dFdx(az0), dFdy(az0)), other = vec2(dFdx(turned), dFdy(turned));
  vec2 du = abs(az0 - 0.5) < 0.25 ? plain : other;
  float lo = max(0.0, look - 0.5 * width);
  float hi = min(PI, look + 0.5 * width);
  if (lo >= uWidestK.x)
  {
    fragment = vec4(0.0);
    return;
  }
  vec2 path = arriving(c, s);
  float turnSign = dot(cross(e, uHole), uDiskN);
  vec4 phMid = samplePhase(look);
  vec4 phLo = samplePhase(lo);
  vec4 phHi = samplePhase(hi);
  int interpMode = 0;
  float logLo = 0.0, invLogW = 0.0;
  if (phLo.z >= 0.0 && phHi.z >= 0.0)
  {
    if (lo > uRows.x + PHASE_FIRST && (hi - lo) <= 0.45 * (lo - uRows.x))
    {
      if ((hi - lo) <= 0.04 * (lo - uRows.x))
        interpMode = 1;
      else
      {
        interpMode = 2;
        logLo = log(lo - uRows.x);
        invLogW = 1.0 / max(log(max(hi - uRows.x, PHASE_FIRST)) - logLo, 1e-9);
      }
    }
    else if (hi < uRows.x - 1e-4)
      interpMode = 1;
  }
  vec3 k0 = vec3(0.0, 0.0, 1.0), k1 = vec3(0.0, 0.0, 1.0), k2 = vec3(0.0, 0.0, 1.0);
  int maxK = lo < uWidestK.z ? 3 : (lo < uWidestK.y ? 2 : 1);
  for (int k = 0; k < 3; ++k)
  {
    if (k >= maxK) break;
    vec3 res = evalCrossing(k, first + float(k) * PI, k == 1 ? turned : az0, du, gradLook, look, width, lo, hi,
                            logLo, invLogW, interpMode, phMid, phLo, phHi, path, turnSign);
    if (k == 0) k0 = res;
    else if (k == 1) k1 = res;
    else k2 = res;
  }
  vec3 light = vec3(0.0);
  float through = 0.0;
  float partial = k0.x * (1.0 - k0.x) + k1.x * (1.0 - k1.x) + k2.x * (1.0 - k2.x);
  if (partial < 1e-4)
  {
    float sum = 0.0, transmit = 1.0;
    if (k0.x > 0.5) { sum += transmit * k0.y; transmit *= k0.z; }
    if (k1.x > 0.5) { sum += transmit * k1.y; transmit *= k1.z; }
    if (k2.x > 0.5) { sum += transmit * k2.y; transmit *= k2.z; }
    if (sum > 0.0) light = exposedFor(sum) * mix(uTint, vec3(1.0), clamp(sum * (1.0 / 2.2) - 0.55, 0.0, 1.0));
    through = transmit;
  }
  else
  {
    for (int m = 0; m < 8; ++m)
    {
      bool on0 = (m & 1) != 0, on1 = (m & 2) != 0, on2 = (m & 4) != 0;
      float share = (on0 ? k0.x : 1.0 - k0.x) * (on1 ? k1.x : 1.0 - k1.x) * (on2 ? k2.x : 1.0 - k2.x);
      if (share <= 1e-6) continue;
      float sum = 0.0, transmit = 1.0;
      if (on0) { sum += transmit * k0.y; transmit *= k0.z; }
      if (on1) { sum += transmit * k1.y; transmit *= k1.z; }
      if (on2) { sum += transmit * k2.y; transmit *= k2.z; }
      light += share * exposedFor(sum) * mix(uTint, vec3(1.0), clamp(sum * (1.0 / 2.2) - 0.55, 0.0, 1.0));
      through += share * transmit;
    }
  }
  fragment = vec4(min(light * uLevel.y, vec3(60000.0)), 1.0 - through);
}
