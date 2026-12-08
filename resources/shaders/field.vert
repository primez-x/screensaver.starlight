#version 300 es
// A star at a place in space. The camera position sets the direction and the light of the star,
// so the stars drift past as the camera travels.
layout(location = 0) in vec4 aPlace;   // position in parsecs (sky axes, the Sun at the origin), peak light at 10 parsecs
layout(location = 1) in vec3 aTint;    // linear RGB colour, largest channel 1
uniform vec3 uEye;                     // camera position in parsecs
uniform mat3 uView;                    // rows: right / tanX, up / tanY, forward
uniform vec4 uField;                   // gain, target lines / 1080, largest light of one star, unused
out vec3 vLight;
out float vRadius;
out float vCore;
void main()
{
  vec3 away = aPlace.xyz - uEye;
  float range2 = max(dot(away, away), 1e-8);
  vec3 light = aTint * (min(aPlace.w * 100.0 / range2, uField.z) * uField.x);
  float peak = max(light.r, max(light.g, light.b));
  const float seen = 1.5e-4;
  vCore = 0.5;
  float reach = max(vCore * log(peak / seen), max(9.68 * log(0.0018 * peak / seen), 98.0 * log(3.1e-5 * peak / seen)));
  vRadius = sqrt(max(reach, 1.0)) + 0.5;
  vLight = light;
  vec3 clip = uView * (away * inversesqrt(range2));
  gl_Position = peak > seen ? vec4(clip.xy, 0.0, clip.z) : vec4(2.0, 2.0, 2.0, 1.0);
  gl_PointSize = 2.0 * vRadius * uField.y;
}
