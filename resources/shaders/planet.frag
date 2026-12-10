#version 300 es
precision highp float;
// A globe, with or without rings, lit by one star: a planet or a moon. Lengths are equatorial radii of the globe.
// Uses analytic ring and globe mip levels so empty scissor pixels exit immediately without trig or screen derivatives.
uniform sampler2D uSurface;          // reflectance by longitude (x) and latitude (y, south to north)
uniform sampler2D uRings;            // by radius from inner to outer edge: rgb reflectance, a optical depth / 4
uniform vec3 uTint;                  // colour of the surface on top of the map
uniform mat3 uCamera;
uniform vec2 uTan;
uniform vec3 uCentre;                // planet centre from the camera
uniform vec3 uAxis, uPrime;          // rotation axis and the direction of longitude zero (unit, perpendicular)
uniform vec4 uSun;                   // direction to the star (unit), light of a white surface that faces the star
uniform vec3 uSunColour;
uniform vec4 uShape;                 // polar radius, ring inner radius, ring outer radius, haze
uniform vec3 uFade;                  // light gain, pixel size at the globe in radii (edge smoothing), share of the globe that shows
in vec2 vNdc;
out vec4 fragment;
const float PI = 3.14159265;
const float LOG2E = 1.44269504;

float globe(vec3 o, vec3 d, out vec3 normal)
{
  float stretch = 1.0 / uShape.x - 1.0;
  vec3 os = o + stretch * dot(o, uAxis) * uAxis, ds = d + stretch * dot(d, uAxis) * uAxis;
  float a = dot(ds, ds), b = dot(os, ds), c = dot(os, os) - 1.0;
  float h = b * b - a * c;
  normal = vec3(0.0);
  if (h < 0.0) return -1.0;
  float t = (-b - sqrt(h)) / a;
  if (t < 0.0) return -1.0;
  vec3 p = os + t * ds;
  normal = normalize(p + stretch * dot(p, uAxis) * uAxis);
  return t;
}

vec4 ringAt(float r, float spread)
{
  float span = max(uShape.z - uShape.y, 1e-4);
  float at = (r - uShape.y) / span;
  float texels = spread * float(textureSize(uRings, 0).x) / span;
  vec4 ring = textureLod(uRings, vec2(at, 0.5), clamp(log2(max(texels, 1.0)), 0.0, 12.0));
  ring *= ring;
  ring.a *= 4.0 * step(0.0, at) * step(at, 1.0) * step(uShape.y, uShape.z - 1e-4);
  return ring;
}

float shadowRadius(vec3 p)
{
  float sa = dot(uSun.xyz, uAxis);
  if (abs(sa) < 1e-6) return -1.0;
  float t = -dot(p, uAxis) / sa;
  return t > 0.0 ? length(p + t * uSun.xyz) : -1.0;
}

void main()
{
  vec3 d = normalize(uCamera * vec3(vNdc * uTan, 1.0));
  vec3 o = -uCentre;
  vec3 normal;
  float surface = globe(o, d, normal);
  float tilt = dot(d, uAxis);
  float hasRings = step(uShape.y, uShape.z - 1e-4);
  float reach = (hasRings > 0.5 && abs(tilt) > 1e-6) ? (-dot(o, uAxis) / tilt) : -1.0;
  vec3 onRings = o + max(reach, 0.0) * d;
  float ringRadius = length(onRings);
  bool hitRing = reach > 0.0 && (surface < 0.0 || reach < surface) && ringRadius >= uShape.y && ringRadius <= uShape.z;
  if (surface < 0.0 && !hitRing)
  {
    fragment = vec4(0.0);
    return;
  }
  vec3 light = vec3(0.0);
  float through = 1.0;
  float invDist = inversesqrt(max(dot(uCentre, uCentre), 1e-8));
  if (hitRing)
  {
    vec3 radDir = onRings / max(ringRadius, 1e-4);
    float proj = dot(radDir, d);
    float ringSpread = uFade.y * (reach * invDist) * 1.15 * sqrt(1.0 + (proj * proj) / max(tilt * tilt, 2.5e-3));
    vec4 ring = ringAt(ringRadius, ringSpread);
    if (ring.a > 0.0)
    {
      float m0 = max(abs(dot(uSun.xyz, uAxis)), 0.02), m = max(abs(tilt), 0.02);
      bool sameSide = dot(uSun.xyz, uAxis) * tilt < 0.0;
      float reflected = m0 / (m0 + m) * (1.0 - exp2(-ring.a * (1.0 / m0 + 1.0 / m) * LOG2E));
      float passed = abs(m0 - m) < 1e-3
        ? ring.a / m0 * exp2(-ring.a / m0 * LOG2E)
        : m0 / (m0 - m) * (exp2(-ring.a / m0 * LOG2E) - exp2(-ring.a / m * LOG2E));
      mediump float toward = dot(d, uSun.xyz);
      mediump float tw = max(toward, 0.0);
      mediump float tw2 = tw * tw, tw4 = tw2 * tw2, tw8 = tw4 * tw4;
      mediump float phase = sameSide ? 0.9 + 0.5 * max(-toward, 0.0) : 0.5 + 2.2 * tw8;
      vec3 unused;
      mediump float lit = globe(onRings, uSun.xyz, unused) > 0.0 ? 0.0 : 1.0;
      light += ring.rgb * uSunColour * (uSun.w * phase * (sameSide ? reflected : passed) * lit);
      through = exp2(-ring.a / m * LOG2E);
    }
  }
  if (surface > 0.0)
  {
    vec3 onGlobe = o + surface * d;
    float latitude = asin(clamp(dot(normalize(onGlobe), uAxis), -1.0, 1.0));
    float longitude = atan(dot(onGlobe, cross(uAxis, uPrime)), dot(onGlobe, uPrime));
    float plain = longitude / (2.0 * PI) + 0.5;
    mediump float m0 = dot(normal, uSun.xyz), m = max(dot(normal, -d), 0.0);
    // Analytic isotropic surface mip level (full-rate textureLod on Mali-G52 instead of slow textureGrad).
    float pxRadii = uFade.y * (surface * invDist);
    float surfTexels = pxRadii * (float(textureSize(uSurface, 0).y) / PI) / max(float(m), 0.12);
    mediump vec3 reflectance = textureLod(uSurface, vec2(plain, latitude / PI + 0.5), clamp(log2(max(surfTexels, 1.0)), 0.0, 10.0)).rgb;
    reflectance *= reflectance * uTint;
    mediump float lit = 1.0;
    if (hasRings > 0.5)
    {
      float shadow = shadowRadius(onGlobe);
      if (shadow >= uShape.y && shadow <= uShape.z)
      {
        float sunA = max(abs(dot(uSun.xyz, uAxis)), 0.02);
        vec3 sDir = normalize(onGlobe + (-dot(onGlobe, uAxis) / dot(uSun.xyz, uAxis)) * uSun.xyz);
        float sProj = dot(sDir, d);
        float shadowSpread = pxRadii * sqrt(1.0 + (sProj * sProj) / max(float(m * m) * sunA * sunA, 2.5e-3));
        lit = exp2(-ringAt(shadow, shadowSpread).a / sunA * LOG2E);
      }
    }
    mediump float day = smoothstep(-0.06, 0.22, m0);
    mediump float shade = exp2(0.86 * log2(max(max(m0, 0.0) + 0.02 * day, 1e-4)) - 0.14 * log2(max(m, 0.03))) * day;
    mediump vec3 globeLight = reflectance * uSunColour * (uSun.w * shade * lit);
    mediump float bd = max(dot(d, uSun.xyz), 0.0);
    mediump float bd2 = bd * bd, bd4 = bd2 * bd2;
    mediump float behind = bd4 * bd4 * bd2;
    mediump float om = 1.0 - m, om2 = om * om, om4 = om2 * om2;
    mediump float rim = (om4 * om) * smoothstep(-0.25, 0.35, m0) + 5.0 * behind * (om4 * om4 * om);
    globeLight += uShape.w * mix(vec3(0.55, 0.68, 1.0), vec3(1.0, 0.86, 0.66), behind) * uSunColour * (uSun.w * rim);
    mediump float sunAxis = dot(uSun.xyz, uAxis);
    mediump float normAxis = dot(normal, uAxis);
    mediump float shine = hasRings * (1.0 - day) * sqrt(max(normAxis * sign(sunAxis), 0.0)) * (1.0 - abs(normAxis));
    globeLight += reflectance * vec3(0.84, 0.78, 0.66) * (0.05 * uSun.w * shine * abs(sunAxis));
    mediump float edge = clamp(m / max(uFade.y * 3.0, 1e-4), 0.0, 1.0);
    light += through * globeLight * edge;
    through *= 1.0 - edge;
  }
  fragment = vec4(light * uFade.x, 1.0 - through) * uFade.z;
}
