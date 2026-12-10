#version 300 es
precision highp float;
// A globe, with or without rings, lit by one star: a planet or a moon. Lengths are equatorial radii of the globe.
// Both maps hold bytes on a square-root scale: the shader squares each texel.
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
// Distance along a ray to the spheroid, or -1. `o` is the ray start from the planet centre.
float globe(vec3 o, vec3 d, out vec3 normal)
{
  // Stretch the polar axis to turn the spheroid into a unit sphere.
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
// Ring matter at radius `r`: rgb reflectance, a optical depth. Zero outside the rings. `spread` is the change of
// that radius across one pixel: the profile is read at the level that holds one sample per pixel, so fine ringlets
// that are smaller than a pixel do not flicker when the camera moves.
vec4 ringAt(float r, float spread)
{
  float at = (r - uShape.y) / max(uShape.z - uShape.y, 1e-4);
  float texels = spread * float(textureSize(uRings, 0).x) / max(uShape.z - uShape.y, 1e-4);
  vec4 ring = textureLod(uRings, vec2(at, 0.5), clamp(log2(max(texels, 1.0)), 0.0, 12.0));
  ring *= ring;
  ring.a *= 4.0 * step(0.0, at) * step(at, 1.0) * step(uShape.y, uShape.z - 1e-4);
  return ring;
}
// Radius at which the line from point `p` to the star crosses the ring plane, or -1 when the star is on the same
// side of the rings as the point.
float shadowRadius(vec3 p)
{
  float t = -dot(p, uAxis) / dot(uSun.xyz, uAxis);
  return t > 0.0 ? length(p + t * uSun.xyz) : -1.0;
}
void main()
{
  vec3 d = normalize(uCamera * vec3(vNdc * uTan, 1.0));
  vec3 o = -uCentre;
  vec3 normal;
  float surface = globe(o, d, normal);
  vec3 light = vec3(0.0);
  float through = 1.0;                 // share of the background that still shows
  // Every value that needs a change across the pixel comes first: the branches below may not take one.
  // Rings: the ray meets the equator plane once.
  float tilt = dot(d, uAxis);
  float reach = -dot(o, uAxis) / tilt;
  vec3 onRings = o + reach * d;
  float ringRadius = length(onRings), ringSpread = fwidth(ringRadius);
  // The globe: longitude and latitude of the surface point, and the place of the ring shadow on that point.
  vec3 onGlobe = o + max(surface, 0.0) * d;
  float latitude = asin(clamp(dot(normalize(onGlobe), uAxis), -1.0, 1.0));
  float longitude = atan(dot(onGlobe, cross(uAxis, uPrime)), dot(onGlobe, uPrime));
  // The seam of the longitude sits where the gradient jumps: take the gradient of a turned copy there.
  float turned = fract(longitude / (2.0 * PI) + 1.0);
  float plain = longitude / (2.0 * PI) + 0.5;
  vec2 dx = abs(plain - 0.5) < 0.25 ? vec2(dFdx(plain), dFdx(latitude / PI)) : vec2(dFdx(turned), dFdx(latitude / PI));
  vec2 dy = abs(plain - 0.5) < 0.25 ? vec2(dFdy(plain), dFdy(latitude / PI)) : vec2(dFdy(turned), dFdy(latitude / PI));
  float shadow = shadowRadius(onGlobe), shadowSpread = fwidth(shadow);
  if (reach > 0.0 && (surface < 0.0 || reach < surface))
  {
    vec4 ring = ringAt(ringRadius, ringSpread);
    if (ring.a > 0.0)
    {
      float m0 = max(abs(dot(uSun.xyz, uAxis)), 0.02), m = max(abs(tilt), 0.02);
      bool sameSide = dot(uSun.xyz, uAxis) * tilt < 0.0;
      // Single scattering in a flat layer: reflection on the lit face, transmission on the dark face.
      float reflected = m0 / (m0 + m) * (1.0 - exp(-ring.a * (1.0 / m0 + 1.0 / m)));
      float passed = abs(m0 - m) < 1e-3 ? ring.a / m0 * exp(-ring.a / m0) : m0 / (m0 - m) * (exp(-ring.a / m0) - exp(-ring.a / m));
      mediump float toward = dot(d, uSun.xyz);     // 1 when the camera looks at the star through the rings
      mediump float tw = max(toward, 0.0);
      mediump float tw2 = tw * tw, tw4 = tw2 * tw2, tw8 = tw4 * tw4;
      // Ring grains scatter back toward the star, and fine dust scatters forward past the star.
      mediump float phase = sameSide ? 0.9 + 0.5 * max(-toward, 0.0) : 0.5 + 2.2 * tw8;
      // The globe casts a shadow on the rings.
      vec3 unused;
      mediump float lit = globe(onRings, uSun.xyz, unused) > 0.0 ? 0.0 : 1.0;
      light += ring.rgb * uSunColour * (uSun.w * phase * (sameSide ? reflected : passed) * lit);
      through = exp(-ring.a / m);
    }
  }
  if (surface > 0.0)
  {
    mediump float m0 = dot(normal, uSun.xyz), m = max(dot(normal, -d), 0.0);
    mediump vec3 reflectance = textureGrad(uSurface, vec2(plain, latitude / PI + 0.5), dx, dy).rgb;
    reflectance *= reflectance * uTint;
    // The rings cast a shadow on the globe.
    mediump float lit = shadow > 0.0 ? exp(-ringAt(shadow, shadowSpread).a / max(abs(dot(uSun.xyz, uAxis)), 0.02)) : 1.0;
    // Minnaert law for a deep atmosphere, with a soft terminator.
    mediump float day = smoothstep(-0.06, 0.22, m0);
    mediump float shade = pow(max(max(m0, 0.0) + 0.02 * day, 1e-4), 0.86) * pow(max(m, 0.03), -0.14) * day;
    mediump vec3 globeLight = reflectance * uSunColour * (uSun.w * shade * lit);
    // Haze at the limb scatters starlight: a thin rim on the day side, and a ring of light round the
    // whole limb when the star stands behind the planet.
    mediump float bd = max(dot(d, uSun.xyz), 0.0);
    mediump float bd2 = bd * bd, bd4 = bd2 * bd2;
    mediump float behind = bd4 * bd4 * bd2;
    mediump float om = 1.0 - m, om2 = om * om, om4 = om2 * om2;
    mediump float rim = (om4 * om) * smoothstep(-0.25, 0.35, m0) + 5.0 * behind * (om4 * om4 * om);
    globeLight += uShape.w * mix(vec3(0.55, 0.68, 1.0), vec3(1.0, 0.86, 0.66), behind) * uSunColour * (uSun.w * rim);
    // The lit face of the rings shines on the night side of the same hemisphere.
    mediump float sunAxis = dot(uSun.xyz, uAxis);
    mediump float normAxis = dot(normal, uAxis);
    mediump float shine = step(uShape.y, uShape.z - 1e-4) * (1.0 - day) * sqrt(max(normAxis * sign(sunAxis), 0.0)) * (1.0 - abs(normAxis));
    globeLight += reflectance * vec3(0.84, 0.78, 0.66) * (0.05 * uSun.w * shine * abs(sunAxis));
    // Smooth the limb over one pixel.
    mediump float edge = clamp(m / max(uFade.y * 3.0, 1e-4), 0.0, 1.0);
    light += through * globeLight * edge;
    through *= 1.0 - edge;
  }
  fragment = vec4(light * uFade.x, 1.0 - through) * uFade.z;
}
