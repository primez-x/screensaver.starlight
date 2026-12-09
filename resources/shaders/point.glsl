// Shared by the point shaders: where a point light shows and how wide the light spreads.
uniform mat3 uView;                    // rows: right / tanX, up / tanY, forward
uniform vec3 uHole;                    // unit direction to the hole
uniform vec4 uPass;                    // 0 primary or 1 secondary image, gain, shadow angle, 1 if a hole bends the light
uniform float uPixel;                  // target lines / 1080
out vec3 vLight;
out float vRadius;
out float vCore;
// Places the point and sets the telescope point spread. `soft` is an extra blur radius in 1080p pixels.
void place(vec3 d, vec3 light, float soft)
{
  float peak = max(light.r, max(light.g, light.b));
  const float seen = 1.5e-4;
  vCore = 0.5 + 2.0 * soft * soft;
  float reach = max(vCore * log(peak / seen), max(9.68 * log(0.0018 * peak / seen), 98.0 * log(3.1e-5 * peak / seen)));
  vRadius = sqrt(max(reach, 1.0)) + 0.5;
  vLight = light;
  vec3 clip = uView * d;
  gl_Position = peak > seen ? vec4(clip.xy, 0.0, clip.z) : vec4(2.0, 2.0, 2.0, 1.0);
  gl_PointSize = 2.0 * vRadius * uPixel;
}
