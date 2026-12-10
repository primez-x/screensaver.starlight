#version 300 es
precision highp float;
// The accretion disk seen from any place outside the disk. A light path stays in the plane through
// the camera, the hole and the pixel. The orbit table gives 1 / radius along that path by the angle
// swept round the hole; the disk plane cuts the path every half turn.
//
// Light that circles the hole shows the disk again as rings at the edge of the shadow, each much thinner than
// the one before. Where a ring is thinner than a pixel, one sample per pixel hits a chance radius and the ring
// breaks into beads. There the pixel takes the ring from running integrals along the look angle: the share of
// the pixel that the lit gas covers, and the light of the gas inside that share.
uniform highp sampler2D uOrbit;      // x: swept angle, y: look angle from the hole direction (cubic spacing round the shadow edge)
uniform highp sampler2D uRings;      // the same grid. Running integrals over the look angle: r of the lit gas, g of the gas
                                     // light, b of that light to the power 1.5, a of that power times the radius
uniform sampler2D uNoise;
uniform mat3 uCamera;
uniform vec2 uTan;
uniform vec3 uHole;                  // unit direction to the hole
uniform vec3 uDiskX, uDiskY, uDiskN; // disk frame: azimuth runs from X toward Y, the gas turns round N
uniform vec4 uRows;                  // shadow angle, widest look angle in the table, 1 / largest swept angle
uniform vec4 uFlow0, uFlow1;         // per flow phase: shear turns, azimuth offset, weight, contrast
uniform vec4 uSpot[4];               // hot spots: azimuth 0..1, radius, gain, 1 / (2 size^2)
uniform int uSpots;
uniform vec4 uDisk;                  // inner radius, outer radius, noise gain, light scale
uniform vec3 uTint;
uniform vec2 uLevel;                 // disk activity, fade
in vec2 vNdc;
out vec4 fragment;
const float PI = 3.14159265;
// STARLIGHT_LENS
// A table at a swept angle and a row. The tables are 32-bit float textures; the boxes do not filter that format,
// so the shader blends the four nearest entries.
vec4 entry(highp sampler2D table, float swept, float row)
{
  ivec2 last = textureSize(table, 0) - 1;
  vec2 place = clamp(vec2(swept * uRows.z, row), 0.0, 1.0) * vec2(last);
  ivec2 cell = min(ivec2(place), last - 1);
  vec2 f = place - vec2(cell);
  vec4 low = mix(texelFetch(table, cell, 0), texelFetch(table, cell + ivec2(1, 0), 0), f.x);
  vec4 high = mix(texelFetch(table, cell + ivec2(0, 1), 0), texelFetch(table, cell + ivec2(1, 1), 0), f.x);
  return mix(low, high, f.y);
}
// Table row of a look angle: cubic spacing puts most rows next to the shadow edge.
float rowOf(float look)
{
  float offset = look - uRows.x;
  return 0.5 + 0.5 * sign(offset) * pow(abs(offset) / (offset < 0.0 ? uRows.x : uRows.y - uRows.x), 1.0 / 3.0);
}
// Light of gas of unit brightness on a circular orbit at radius `r`, before the shift of the light: the flux of a
// thin disk with soft edges. The renderer fills the running integrals with the same function.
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
  return level * sqrt(min(level / 2.2, 4.0));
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
void crossings(vec3 d, float width, out float radius[3], out float azimuth[3], out float cover[3], out vec2 level[3], out float clear[3], out float reach[3])
{
  float c = dot(d, uHole);
  vec3 across = d - c * uHole;
  float s = length(across);
  vec2 path = arriving(c, s);
  float impact = path.x;
  vec3 e = across / max(s, 1e-9);
  float look = atan(s, c);
  float row = rowOf(look), rowNear = rowOf(look - 0.5 * width), rowFar = rowOf(look + 0.5 * width);
  // The running integrals are exact where a pixel spans a few rows of the table.
  float dense = smoothstep(1.0, 3.0, (rowFar - rowNear) * float(textureSize(uOrbit, 0).y - 1));
  // First crossing of the disk plane, as swept angle in (0, pi].
  float first = atan(dot(uHole, uDiskN), dot(e, uDiskN));
  first += first <= 0.0 ? PI : 0.0;
  // Angular momentum of the light about the disk axis, per unit energy.
  float momentum = impact * dot(cross(e, uHole), uDiskN);
  float inside = look < uRows.y && impact >= 0.0 ? 1.0 : 0.0;
  float low = 1.0 / (uDisk.y + 1.0), high = 1.0 / (uDisk.x - 0.5);
  for (int k = 0; k < 3; ++k)
  {
    float swept = first + float(k) * PI;
    vec3 p = sin(swept) * e - cos(swept) * uHole;
    azimuth[k] = atan(dot(p, uDiskY), dot(p, uDiskX)) / 6.2831853 + 0.5;
    // One sample at the middle of the pixel.
    float u = entry(uOrbit, swept, row).r;
    float r = 1.0 / clamp(u, low, high), edge;
    float light = gasLight(r, edge) * step(low, u) * step(u, high);
    float covered = inside * step(low, u) * step(u, high), mean = light, span = 0.0;
    // The radii at both ends of the pixel. One sample holds a pixel that spans less than half a hole mass of the
    // disk: the gas shows the same detail as before. A pixel that spans more takes the running integrals.
    float ringed = 0.0;
    if (dense > 0.0)
    {
      span = abs(1.0 / clamp(entry(uOrbit, swept, rowFar).r, low, high) - 1.0 / clamp(entry(uOrbit, swept, rowNear).r, low, high));
      ringed = dense * smoothstep(0.5, 2.0, span);
    }
    if (ringed > 0.0)
    {
      // The pixel as an interval of the look angle.
      vec4 sum = entry(uRings, swept, rowFar) - entry(uRings, swept, rowNear);
      float lit = max(sum.r, 0.0), plain = max(sum.g, 0.0), power = max(sum.b, 0.0);
      float ringRadius = clamp(power > 1e-12 ? sum.a / power : uDisk.x + 1.0, uDisk.x, uDisk.y + 1.0), ringEdge = 0.0;
      // Gas without light lets all light pass: the edge share comes from the mean radius of the lit gas.
      if (power > 1e-12) gasLight(ringRadius, ringEdge);
      covered = mix(covered, inside * clamp(lit / width, 0.0, 1.0), ringed);
      light = mix(light, lit > 1e-12 ? pow(power / lit, 2.0 / 3.0) : 0.0, ringed);
      mean = mix(mean, lit > 1e-12 ? plain / lit : 0.0, ringed);
      r = mix(r, ringRadius, ringed);
      edge = mix(edge, ringEdge, ringed);
    }
    float held = max(r, uDisk.x);
    // Doppler and gravity shift of gas on a circular orbit, seen by the camera; the light scales with the third power.
    float shift = (1.0 + pow(held, -1.5) * momentum) / (sqrt(max(1.0 - 3.0 / held, 1e-3)) * max(path.y, 1e-6));
    radius[k] = r;
    cover[k] = covered;
    level[k] = vec2(light, mean) / (shift * shift * shift);
    clear[k] = 1.0 - clamp(edge * (0.55 + 0.4 * smoothstep(0.0, 1.2, light)), 0.0, 0.96);
    reach[k] = ringed * span;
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
  crossings(d, width, radius, azimuth, cover, level, clear, reach);
  for (int k = 0; k < 3; ++k)
  {
    // The azimuth wraps at 0 and 1; a second copy wraps at 0.5. Each pixel takes the gradient of the
    // copy that does not wrap near that pixel.
    float turned = fract(azimuth[k] + 0.5);
    vec2 plain = vec2(dFdx(azimuth[k]), dFdy(azimuth[k])), other = vec2(dFdx(turned), dFdy(turned));
    vec2 du = abs(azimuth[k] - 0.5) < 0.25 ? plain : other;
    // Radial gradient of the noise: from the screen, and at least the span of the pixel on the disk where a ring
    // is thinner than the pixel. There the mean radius hardly changes over the screen.
    vec2 dv = vec2(dFdx(radius[k]), dFdy(radius[k]));
    dv *= max(1.0, reach[k] / max(length(dv), 1e-6));
    vec2 both = level[k] * (gas(azimuth[k], radius[k], du, dv / (uDisk.y - uDisk.x)) * uDisk.w * uLevel.x);
    // The mean of the display curve over the gas in the pixel is at most the curve of the mean of level^1.5 and at
    // most the curve above the cap of the mean level. The smaller of both, turned back into one level.
    float shown = min(pow(both.x, 1.5) / sqrt(2.2), 2.0 * both.y);
    lit[k] = shown <= 17.6 ? pow(shown * sqrt(2.2), 2.0 / 3.0) : 0.5 * shown;
  }
  // A crossing covers a share of the pixel. The eight cases of covered and open crossings add up, each with the
  // light of that case: the display curve is not linear, so the mean light must not go through the curve.
  vec3 light = vec3(0.0);
  float through = 0.0;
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
    // The hottest gas turns white.
    light += share * exposedFor(sum) * mix(uTint, vec3(1.0), clamp(sum / 2.2 - 0.55, 0.0, 1.0));
    through += share * transmit;
  }
  fragment = vec4(light * uLevel.y, 1.0 - through);
}
