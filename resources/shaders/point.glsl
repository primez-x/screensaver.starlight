// Shared by the point shaders: where a point light shows and how wide the light spreads.
uniform mat3 uView;                    // rows: right / tanX, up / tanY, forward
uniform vec3 uHole;                    // unit direction to the hole
uniform vec4 uPass;                    // 0 primary or 1 secondary image, gain, shadow angle, 1 if a hole bends the light
uniform float uPixel;                  // target lines / 1080
uniform float uSeen;                   // visibility cutoff in linear scene light (1.5e-4 / clamp(exposure * 2, 0.01, 1))
out vec3 vLight;
out float vRadius;
out float vInvCore;
out float vPeak;
// Places the point and sets the telescope point spread. `soft` is an extra blur radius in 1080p pixels.
void place(vec3 d, vec3 light, float soft)
{
  float seen = max(uSeen, 1.5e-4);
  float peak = max(light.r, max(light.g, light.b));
  vec3 clip = uView * d;
  if (peak <= seen || clip.z <= 0.0 || abs(clip.x) > clip.z * 1.25 || abs(clip.y) > clip.z * 1.25)
  {
    vLight = vec3(0.0);
    vRadius = 0.0;
    vInvCore = 1.0;
    vPeak = 0.0;
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    gl_PointSize = 1.0;
    return;
  }
  float core = 0.5 + 2.0 * soft * soft;
  float invSeen = peak * (1.0 / seen);
  float reach = core * log(invSeen);
  if (peak > 0.08) reach = max(reach, 9.68 * log(0.0018 * invSeen));
  if (peak > 4.5) reach = max(reach, 98.0 * log(3.1e-5 * invSeen));
  vRadius = sqrt(max(reach, 1.0)) + 0.5;
  vInvCore = 1.0 / core;
  vPeak = peak;
  vLight = light;
  gl_Position = vec4(clip.xy, 0.0, clip.z);
  gl_PointSize = 2.0 * vRadius * uPixel;
}
