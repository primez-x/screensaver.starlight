#version 300 es
// A point light, bent by the hole when one is near. aSource.w is the squared Einstein angle of the
// lens for that light: negative selects the exact far-sky table, zero or more a body near the hole.
layout(location = 0) in vec4 aSource;  // unit direction (sky coordinates), lens strength
layout(location = 1) in vec3 aLight;   // linear RGB peak light
layout(location = 2) in float aSoft;   // extra blur radius in 1080p pixels
uniform mat3 uView;                    // rows: right / tanX, up / tanY, forward
uniform vec3 uHole;
uniform highp sampler2D uImages;       // star images by source angle. Row 0: primary (angle, gain), secondary (angle, gain); row 1: their energy gains
uniform vec4 uPass;                    // 0 primary or 1 secondary image, gain, shadow angle, 1 if a hole bends the light
uniform float uPixel;                  // target lines / 1080
out vec3 vLight;
out float vRadius;
out float vCore;
const float PI = 3.14159265;
// Colour of light whose frequency changed by the factor `g`: bluer above 1, redder below. The largest channel stays.
vec3 shifted(vec3 rgb, float g)
{
  float k = clamp(log2(max(g, 1e-3)), -3.0, 3.0);
  vec3 t = rgb * exp2(k * vec3(-0.9, 0.0, 1.1));
  return t * (max(rgb.r, max(rgb.g, rgb.b)) / max(max(t.r, max(t.g, t.b)), 1e-9));
}
void main()
{
  vec3 d = aSource.xyz;
  float gain = 1.0, energy = 1.0;
  if (uPass.w > 0.5)
  {
    float c = clamp(dot(aSource.xyz, uHole), -1.0, 1.0);
    vec3 e = normalize(aSource.xyz - c * uHole);
    float beta = atan(length(aSource.xyz - c * uHole), c);
    float side = 1.0 - 2.0 * uPass.x;
    vec2 image;
    if (aSource.w < 0.0)
    {
      float at = sqrt(beta / PI) * float(textureSize(uImages, 0).x - 1);
      int index = int(at);
      vec4 low = texelFetch(uImages, ivec2(index, 0), 0);
      int next = min(index + 1, textureSize(uImages, 0).x - 1);
      vec4 lens = mix(low, texelFetch(uImages, ivec2(next, 0), 0), at - float(index));
      image = mix(lens.xy, lens.zw, uPass.x);
      vec2 shift = mix(texelFetch(uImages, ivec2(index, 1), 0).xy, texelFetch(uImages, ivec2(next, 1), 0).xy, at - float(index));
      energy = mix(shift.x, shift.y, uPass.x);
    }
    else
    {
      // Point lens: theta = (beta +- sqrt(beta^2 + 4 E^2)) / 2, magnification from the same equation.
      float root = sqrt(beta * beta + 4.0 * aSource.w);
      float theta = 0.5 * (beta + side * root);
      float ratio = aSource.w / max(theta * theta, 1e-9);
      image = vec2(abs(theta), min(1.0 / max(abs(1.0 - ratio * ratio), 0.02), 30.0));
      image.y *= step(uPass.z, image.x) * (uPass.x > 0.5 ? step(1e-7, aSource.w) : 1.0);
    }
    d = cos(image.x) * uHole + side * sin(image.x) * e;
    gain = image.y;
  }
  else if (uPass.x > 0.5)
    gain = 0.0;
  vec3 light = shifted(aLight, energy) * (gain * uPass.y);
  float peak = max(light.r, max(light.g, light.b));
  const float seen = 1.5e-4;
  vCore = 0.5 + 2.0 * aSoft * aSoft;
  float reach = max(vCore * log(peak / seen), max(9.68 * log(0.0018 * peak / seen), 98.0 * log(3.1e-5 * peak / seen)));
  vRadius = sqrt(max(reach, 1.0)) + 0.5;
  vLight = light;
  vec3 clip = uView * d;
  gl_Position = peak > seen ? vec4(clip.xy, 0.0, clip.z) : vec4(2.0, 2.0, 2.0, 1.0);
  gl_PointSize = 2.0 * vRadius * uPixel;
}
