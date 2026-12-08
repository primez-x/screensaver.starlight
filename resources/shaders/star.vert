#version 300 es
// A point light behind the hole. aSource.w is the squared Einstein angle of the lens for that light:
// negative selects the exact far-sky table (catalogue stars), zero or more a body near the hole.
layout(location = 0) in vec4 aSource;  // unit direction (ICRS), lens strength
layout(location = 1) in vec3 aLight;   // linear RGB peak light
layout(location = 2) in float aSoft;   // extra blur radius in 1080p pixels (gas)
uniform vec3 uHole, uRight, uUp;
uniform mat3 uView;
uniform highp sampler2D uLens;
uniform sampler2D uCover;
uniform vec4 uMap;                     // camera distance, 1 / map width, 1 / map height (masses), pixel scale
uniform vec3 uPass;                    // 0 primary or 1 secondary image, gain, shadow angle
uniform vec2 uSoft;                    // this pass draws lights with aSoft inside [x, y)
out vec3 vLight;
out float vRadius;
out float vCore;
const float PI = 3.14159265;
void main()
{
  float c = clamp(dot(aSource.xyz, uHole), -1.0, 1.0);
  vec3 e = normalize(aSource.xyz - c * uHole);
  float beta = acos(c);
  float side = 1.0 - 2.0 * uPass.x;
  vec2 image;
  if (aSource.w < 0.0)
  {
    float at = sqrt(beta / PI) * float(textureSize(uLens, 0).x - 1);
    int index = int(at);
    vec4 low = texelFetch(uLens, ivec2(index, 0), 0);
    vec4 lens = mix(low, texelFetch(uLens, ivec2(index + 1, 0), 0), at - float(index));
    image = mix(lens.xy, lens.zw, uPass.x);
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
  vec3 d = cos(image.x) * uHole + side * sin(image.x) * e;
  // The disk and the shadow hide far stars. Bodies near the hole carry their own cover in aLight.
  float along = dot(d, uHole);
  vec2 uv = vec2(dot(d, uRight), -dot(d, uUp)) * (uMap.x / max(along, 1e-3)) * uMap.yz + 0.5;
  float cover = 1.0;
  if (aSource.w < 0.0 && along > 0.0 && all(lessThan(abs(uv - 0.5), vec2(0.5))))
    cover = textureLod(uCover, uv, 0.0).r;
  vec3 light = aLight * (image.y * cover * uPass.y);
  float peak = max(light.r, max(light.g, light.b));
  const float seen = 1.5e-4;
  vCore = 0.5 + 2.0 * aSoft * aSoft;
  float reach = max(vCore * log(peak / seen), max(9.68 * log(0.0018 * peak / seen), 98.0 * log(3.1e-5 * peak / seen)));
  vRadius = sqrt(max(reach, 1.0)) + 0.5;
  vLight = light;
  vec3 clip = uView * d;
  bool wanted = peak > seen && aSoft >= uSoft.x && aSoft < uSoft.y;
  gl_Position = wanted ? vec4(clip.xy, 0.0, clip.z) : vec4(2.0, 2.0, 2.0, 1.0);
  gl_PointSize = 2.0 * vRadius * uMap.w;
}
