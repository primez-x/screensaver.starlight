#version 300 es
precision highp float;
// The Milky Way as a thin glowing slab, seen from inside or from far outside. Lengths are kiloparsecs
// in galactic axes with the Sun at the origin: x toward the galactic centre, y toward longitude 90, z north.
// The map is a top view of the disk.
//
// Rays clip analytically to the offset map rectangle; segments outside the map integrate the uniform 0.25
// exterior dust floor in closed form via erf(), avoiding empty march iterations while keeping exact extinction.
uniform sampler2D uMap;              // top view of the galaxy, display values, with smaller levels
uniform mat3 uCamera;
uniform vec2 uTan;
uniform mat3 uGalactic;              // sky direction to galactic direction
uniform vec3 uEye;                   // camera position
uniform vec4 uMapPlace;              // map coordinate of the Sun (u, v from the top), 1 / map width in kiloparsecs, map texels per kiloparsec
uniform vec4 uLook;                  // light gain, dust strength, star layer height, max march steps of a flat ray
uniform vec2 uDetail;                // height levels of a steep ray, view angle of one pixel of the target
in vec2 vNdc;
out vec4 fragment;
const float INV_SIGMA_Z = 10.1015254;          // 1 / sqrt(0.0098)
const float HALF_SQRT_PI_SIGMA = 0.08773207;   // sqrt(0.0098 * pi) / 2
const float LOG2E = 1.44269504;
// sRGB-to-linear with exact linear toe below 0.04045 (zero pow(), mediump on Mali-G52).
mediump vec3 srgbToLinear(mediump vec3 s)
{
  mediump vec3 t = max((s + 0.055) * (1.0 / 1.055), vec3(0.0));
  mediump vec3 sq = sqrt(t);
  mediump vec3 hi = (t * t) * (0.057288 + 1.169574 * sq - 0.315658 * t + 0.088976 * (sq * t));
  return mix(s * (1.0 / 12.92), hi, step(vec3(0.04045), s));
}
// Abramowitz-Stegun 7.1.26 error function (max error 1.5e-7).
float fastErf(float x)
{
  float a = abs(x);
  float t = 1.0 / (1.0 + 0.3275911 * a);
  float poly = t * (0.254829592 + t * (-0.284496736 + t * (1.421413741 + t * (-1.453152027 + t * 1.061405429))));
  return sign(x) * (1.0 - poly * exp(-a * a));
}
// Exact Gaussian optical depth integral of the 0.25 exterior dust floor over ray segment [ta, tb].
// Matches exp(-z^2 / 0.0098) * (0.07 * 0.25 / 0.175) = 0.1 * exp(-z^2 / 0.0098).
vec3 exteriorTransmit(float oz, float dz, float ta, float tb)
{
  if (tb <= ta) return vec3(1.0);
  float integral = 0.0;
  if (abs(dz) > 1e-5)
  {
    float za = (oz + ta * dz) * INV_SIGMA_Z;
    float zb = (oz + tb * dz) * INV_SIGMA_Z;
    if (min(abs(za), abs(zb)) > 4.5 && za * zb > 0.0) return vec3(1.0);
    integral = (HALF_SQRT_PI_SIGMA / dz) * (fastErf(zb) - fastErf(za));
  }
  else
  {
    float z2 = oz * oz * (1.0 / 0.0098);
    if (z2 > 18.0) return vec3(1.0);
    integral = (tb - ta) * exp(-z2);
  }
  return exp(-uLook.y * max(integral, 0.0) * 0.1 * vec3(0.7, 1.0, 1.4));
}
// Height of the star layer over the map place `xy`: thicker round the centre, where the bar and the bulge stand.
float layerHeight(vec2 xy)
{
  vec2 fromCentre = xy - vec2(8.0, 0.0);
  float d2 = dot(fromCentre, fromCentre);
  return d2 < 90.0 ? uLook.z * (1.0 + 3.2 * exp2(-d2 * (LOG2E / 7.0))) : uLook.z;
}
// Face-on light of the disk at map coordinate `uv` inside [0, 1]^2.
mediump vec3 sampleMapUv(vec2 uv, float span)
{
  mediump vec3 shown = textureLod(uMap, uv, log2(max(span * uMapPlace.w, 1.0))).rgb;
  return srgbToLinear(shown);
}
// Ray-interval intersection with the [0, 1]^2 map rectangle in UV space.
void clipMap(vec2 o, vec2 d, out float tEnter, out float tExit)
{
  vec2 uv0 = vec2(uMapPlace.x - o.y * uMapPlace.z, uMapPlace.y - o.x * uMapPlace.z);
  vec2 duv = vec2(-d.y * uMapPlace.z, -d.x * uMapPlace.z);
  float tx0 = -1e9, tx1 = 1e9, ty0 = -1e9, ty1 = 1e9;
  if (abs(duv.x) > 1e-8)
  {
    float a = -uv0.x / duv.x, b = (1.0 - uv0.x) / duv.x;
    tx0 = min(a, b); tx1 = max(a, b);
  }
  else if (uv0.x < 0.0 || uv0.x > 1.0) { tx0 = 1.0; tx1 = -1.0; }
  if (abs(duv.y) > 1e-8)
  {
    float a = -uv0.y / duv.y, b = (1.0 - uv0.y) / duv.y;
    ty0 = min(a, b); ty1 = max(a, b);
  }
  else if (uv0.y < 0.0 || uv0.y > 1.0) { ty0 = 1.0; ty1 = -1.0; }
  tEnter = max(tx0, ty0);
  tExit = min(tx1, ty1);
}
void main()
{
  vec3 d = uGalactic * normalize(uCamera * vec3(vNdc * uTan, 1.0));
  vec3 o = uEye;
  float steep = abs(d.z);
  // Early reject rays completely above or below the galaxy slab heading away from the disk.
  if ((o.z > 2.2 && d.z >= 0.0) || (o.z < -2.2 && d.z <= 0.0))
  {
    fragment = vec4(0.0);
    return;
  }
  float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
  float tMapIn, tMapOut;
  clipMap(o.xy, d.xy, tMapIn, tMapOut);
  float xyLen = length(d.xy);
  // Steep rays use height levels, flat rays a march by distance; between, both blend.
  float byLevel = smoothstep(0.10, 0.24, steep);
  mediump vec3 lightA = vec3(0.0), throughA = vec3(1.0);
  if (byLevel > 0.0)
  {
    vec2 base = o.xy + d.xy * (-o.z / d.z);
    float height = layerHeight(base);
    float zLim = height * 4.15;
    float tz0 = (-zLim - o.z) / d.z, tz1 = (zLim - o.z) / d.z;
    float sNear = max(min(tz0, tz1), 0.0), sFar = max(tz0, tz1);
    float mNear = max(sNear, tMapIn), mFar = min(sFar, tMapOut);
    if (mFar <= mNear)
    {
      // Ray misses the galaxy map entirely: exact analytical exterior dust only, zero loop iterations.
      throughA = exteriorTransmit(o.z, d.z, sNear, sFar);
    }
    else
    {
      float slant = 1.0 / steep;
      float invLevels = 1.0 / uDetail.x;
      mediump float piece = float(slant * invLevels);
      mediump float pieceGain = piece * float(uLook.x);
      mediump float dustScale = -float(uLook.y) * piece;
      float levels = uDetail.x;
      for (int ki = 0; ki < 64; ++ki)
      {
        float k = float(ki);
        if (k >= levels) break;
        float share = (k + jitter) * invLevels;
        float u = clamp((d.z > 0.0 ? share : 1.0 - share) * 2.0 - 1.0, -0.9995, 0.9995);
        float z = height * atanh(u);
        float t = (z - o.z) / d.z;
        if (t <= 0.0) continue;
        vec2 pxy = o.xy + d.xy * t;
        vec2 uv = vec2(uMapPlace.x - pxy.y * uMapPlace.z, uMapPlace.y - pxy.x * uMapPlace.z);
        mediump vec3 colour = vec3(0.0);
        if (all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))))
        {
          float inside = 1.0 - u * u;
          float apart = 2.0 * height * invLevels / max(inside, 0.002) * xyLen * slant;
          colour = sampleMapUv(uv, max(t * uDetail.y, 0.5 * apart));
          lightA += throughA * colour * pieceGain;
        }
        // sech^2(atanh(u)) = 1 - u^2 avoids cosh(); dust vanishes for |z| > 0.42 kpc.
        if (abs(z) < 0.42)
        {
          float inside = 1.0 - u * u;
          mediump float dust = exp2(float(-z * z * (LOG2E / 0.0098))) * (0.07 / 0.175) * (0.25 + 2.2 * max(colour.b, colour.g))
                               / float(max(inside / (2.0 * height), 1e-4));
          throughA *= exp2((dustScale * LOG2E * dust) * vec3(0.7, 1.0, 1.4));
        }
      }
    }
  }
  mediump vec3 light = vec3(0.0), through = vec3(1.0);
  if (byLevel < 1.0)
  {
    // The ray runs along the layer: tighten the vertical slab bound to the ray's closest approach to the bulge at (8, 0).
    vec2 toBulge = vec2(8.0, 0.0) - o.xy;
    float tBulge = clamp(dot(toBulge, d.xy) / max(dot(d.xy, d.xy), 1e-6), max(tMapIn, 0.0), max(tMapOut, 0.0));
    vec2 closestBulge = o.xy + d.xy * tBulge - vec2(8.0, 0.0);
    float bulgeD2 = dot(closestBulge, closestBulge);
    float maxH = bulgeD2 < 90.0 ? uLook.z * (1.0 + 3.2 * exp(-bulgeD2 * (1.0 / 7.0))) : uLook.z;
    float reach = min(1.6, 6.2 * maxH);
    float t0 = steep > 1e-5 ? (-reach - o.z) / d.z : -1e9, t1 = steep > 1e-5 ? (reach - o.z) / d.z : 1e9;
    float near = max(min(t0, t1), 0.0), far = min(max(t0, t1), near + 70.0);
    if (abs(o.z) > reach && steep <= 1e-5) far = near;
    float mNear = max(near, tMapIn), mFar = min(far, tMapOut);
    if (mFar <= mNear)
    {
      // Ray misses the galaxy map: exact exterior dust over [near, far], zero loop iterations.
      through = exteriorTransmit(o.z, d.z, near, far);
    }
    else
    {
      // Exact analytical exterior dust before entering the map rectangle.
      through *= exteriorTransmit(o.z, d.z, near, mNear);
      float chord = mFar - mNear;
      // Scale step count to both horizontal chord length and vertical dust-lane slope, capped at uLook.w.
      float steps = clamp(ceil(max(chord * (1.0 / 0.32), chord * steep * (1.0 / 0.022))), 10.0, uLook.w);
      float stride = chord / steps;
      mediump float strideGain = float(stride * uLook.x);
      mediump float strideDust = -float(uLook.y * stride);
      float halfStepXy = 0.5 * stride * xyLen;
      vec2 uvStart = vec2(uMapPlace.x - o.y * uMapPlace.z, uMapPlace.y - o.x * uMapPlace.z);
      vec2 uvStep = vec2(-d.y * uMapPlace.z, -d.x * uMapPlace.z);
      for (int ii = 0; ii < 112; ++ii)
      {
        float i = float(ii);
        if (i >= steps) break;
        float t = mNear + (i + jitter) * stride;
        vec3 p = o + d * t;
        float az = abs(p.z);
        float height = layerHeight(p.xy);
        float xh = az / height;
        // Skip map fetch completely where both star density (sech^2 < 9e-6) and dust (|z| >= 0.42) vanish.
        if (xh >= 6.5 && az >= 0.42) continue;
        vec2 uv = uvStart + uvStep * t;
        mediump vec3 colour = sampleMapUv(uv, max(t * uDetail.y, halfStepXy));
        if (xh < 6.5)
        {
          mediump float ex = exp2(float(-xh * LOG2E));
          mediump float layer = 2.0 * ex / (1.0 + ex * ex);
          mediump float stars = layer * layer / float(2.0 * height);
          light += through * colour * (stars * strideGain);
        }
        // In the flat branch stars cancels out of dustShare * stars identically inside |z| < 0.42 kpc.
        if (az < 0.42)
        {
          mediump float dust = exp2(float(-az * az * (LOG2E / 0.0098))) * (0.07 / 0.175) * (0.25 + 2.2 * max(colour.b, colour.g));
          through *= exp2((strideDust * LOG2E * dust) * vec3(0.7, 1.0, 1.4));
          if (through.r < 0.004) break;
        }
      }
      // Exact analytical exterior dust after exiting the map rectangle.
      if (through.r >= 0.004) through *= exteriorTransmit(o.z, d.z, mFar, far);
    }
  }
  light = mix(light, lightA, float(byLevel));
  through = mix(through, throughA, float(byLevel));
  fragment = vec4(light, 1.0 - through.g);
}
