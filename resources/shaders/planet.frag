#version 300 es
precision highp float;
// A planet with rings, lit by one star. Lengths are equatorial radii of the planet.
uniform sampler2D uSurface;          // reflectance by longitude (x) and latitude (y, south to north)
uniform sampler2D uRings;            // by radius from inner to outer edge: rgb reflectance, a optical depth / 4
uniform mat3 uCamera;
uniform vec2 uTan;
uniform vec3 uCentre;                // planet centre from the camera
uniform vec3 uAxis, uPrime;          // rotation axis and the direction of longitude zero (unit, perpendicular)
uniform vec4 uSun;                   // direction to the star (unit), light of a white surface that faces the star
uniform vec3 uSunColour;
uniform vec4 uShape;                 // polar radius, ring inner radius, ring outer radius, haze
uniform vec2 uFade;                  // light gain, pixel size at the planet in radii (edge smoothing)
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
// Ring matter at radius `r`: rgb reflectance, a optical depth. Zero outside the rings.
vec4 ringAt(float r)
{
  float at = (r - uShape.y) / max(uShape.z - uShape.y, 1e-4);
  vec4 ring = textureLod(uRings, vec2(at, 0.5), 0.0);
  ring.a *= 4.0 * step(0.0, at) * step(at, 1.0) * step(uShape.y, uShape.z - 1e-4);
  return ring;
}
// Share of the starlight that reaches point `p`: the rings and the globe cast shadows.
float sunlight(vec3 p, bool onRing)
{
  float lit = 1.0;
  vec3 normal;
  if (onRing)
    lit *= globe(p, uSun.xyz, normal) > 0.0 ? 0.0 : 1.0;
  else
  {
    float side = dot(uSun.xyz, uAxis);
    float t = -dot(p, uAxis) / side;
    if (t > 0.0) lit *= exp(-ringAt(length(p + t * uSun.xyz)).a / max(abs(side), 0.02));
  }
  return lit;
}
void main()
{
  vec3 d = normalize(uCamera * vec3(vNdc * uTan, 1.0));
  vec3 o = -uCentre;
  vec3 normal;
  float surface = globe(o, d, normal);
  vec3 light = vec3(0.0);
  float through = 1.0;                 // share of the background that still shows
  // Rings: the ray meets the equator plane once.
  float tilt = dot(d, uAxis);
  float reach = -dot(o, uAxis) / tilt;
  if (reach > 0.0 && (surface < 0.0 || reach < surface))
  {
    vec3 p = o + reach * d;
    vec4 ring = ringAt(length(p));
    if (ring.a > 0.0)
    {
      float m0 = max(abs(dot(uSun.xyz, uAxis)), 0.02), m = max(abs(tilt), 0.02);
      bool sameSide = dot(uSun.xyz, uAxis) * tilt < 0.0;
      // Single scattering in a flat layer: reflection on the lit face, transmission on the dark face.
      float reflected = m0 / (m0 + m) * (1.0 - exp(-ring.a * (1.0 / m0 + 1.0 / m)));
      float passed = abs(m0 - m) < 1e-3 ? ring.a / m0 * exp(-ring.a / m0) : m0 / (m0 - m) * (exp(-ring.a / m0) - exp(-ring.a / m));
      float toward = dot(d, uSun.xyz);     // 1 when the camera looks at the star through the rings
      // Ring grains scatter back toward the star, and fine dust scatters forward past the star.
      float phase = sameSide ? 0.9 + 0.5 * max(-toward, 0.0) : 0.5 + 2.2 * pow(max(toward, 0.0), 8.0);
      light += ring.rgb * uSunColour * (uSun.w * phase * (sameSide ? reflected : passed) * sunlight(p, true));
      through = exp(-ring.a / m);
    }
  }
  if (surface > 0.0)
  {
    vec3 p = o + surface * d;
    float m0 = dot(normal, uSun.xyz), m = max(dot(normal, -d), 0.0);
    float latitude = asin(clamp(dot(normalize(p), uAxis), -1.0, 1.0));
    float longitude = atan(dot(p, cross(uAxis, uPrime)), dot(p, uPrime));
    // The seam of the longitude sits where the gradient jumps: take the gradient of a turned copy there.
    float turned = fract(longitude / (2.0 * PI) + 1.0);
    float plain = longitude / (2.0 * PI) + 0.5;
    vec2 dx = abs(plain - 0.5) < 0.25 ? vec2(dFdx(plain), dFdx(latitude / PI)) : vec2(dFdx(turned), dFdx(latitude / PI));
    vec2 dy = abs(plain - 0.5) < 0.25 ? vec2(dFdy(plain), dFdy(latitude / PI)) : vec2(dFdy(turned), dFdy(latitude / PI));
    vec3 reflectance = textureGrad(uSurface, vec2(plain, latitude / PI + 0.5), dx, dy).rgb;
    // Minnaert law for a deep atmosphere, with a soft terminator.
    float day = smoothstep(-0.06, 0.22, m0);
    float shade = pow(max(m0, 0.0) + 0.02 * day, 0.86) * pow(max(m, 0.03), -0.14) * day;
    vec3 globeLight = reflectance * uSunColour * (uSun.w * shade * sunlight(p, false));
    // Haze at the limb scatters starlight: a thin rim on the day side, and a ring of light round the
    // whole limb when the star stands behind the planet.
    float behind = pow(max(dot(d, uSun.xyz), 0.0), 10.0);
    float rim = pow(1.0 - m, 5.0) * smoothstep(-0.25, 0.35, m0) + 5.0 * behind * pow(1.0 - m, 9.0);
    globeLight += uShape.w * mix(vec3(0.55, 0.68, 1.0), vec3(1.0, 0.86, 0.66), behind) * uSunColour * (uSun.w * rim);
    // The lit face of the rings shines on the night side of the same hemisphere.
    float ringSide = sign(dot(uSun.xyz, uAxis));
    float shine = step(uShape.y, uShape.z - 1e-4) * (1.0 - day) * sqrt(max(dot(normal, uAxis) * ringSide, 0.0)) * (1.0 - abs(dot(normal, uAxis)));
    globeLight += reflectance * vec3(0.84, 0.78, 0.66) * (0.05 * uSun.w * shine * abs(dot(uSun.xyz, uAxis)));
    // Smooth the limb over one pixel.
    float edge = clamp(m / max(uFade.y * 3.0, 1e-4), 0.0, 1.0);
    light += through * globeLight * edge;
    through *= 1.0 - edge;
  }
  fragment = vec4(light * uFade.x, 1.0 - through);
}
