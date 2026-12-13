// Shared by the point shaders: where a point light shows and how wide the light spreads.
uniform mat3 uView;                    // rows: right / tanX, up / tanY, forward
uniform vec3 uHole;                    // unit direction to the hole
uniform vec4 uPass;                    // 0 primary or 1 secondary image, gain, shadow angle, 1 if a hole bends the light
uniform float uPixel;                  // target lines / 1080
uniform float uSeen;                   // visibility cutoff in linear scene light
out vec3 vLight;
out float vRad2;
out float vInvCoreLog2;
out float vPeak;
// Places the point and sets the telescope point spread. `soft` is an extra blur radius in 1080p pixels.
void place(vec3 clip, vec3 light, float soft)
{
  float seen = max(uSeen, 1.5e-4);
  float peak = max(light.r, max(light.g, light.b));
  if (peak <= seen || clip.z <= 0.0 || abs(clip.x) > clip.z * 1.25 || abs(clip.y) > clip.z * 1.25)
  {
    vLight = vec3(0.0);
    vRad2 = 0.0;
    vInvCoreLog2 = 1.0;
    vPeak = 0.0;
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    gl_PointSize = 1.0;
    return;
  }
  float core = 0.5 + 2.0 * soft * soft;
  float invSeen = peak * (1.0 / seen);
  float logInv = log2(invSeen) * 0.69314718;
  float reach = core * logInv;
  if (peak > 0.08) reach = max(reach, 9.68 * (logInv - 6.3199686));
  if (peak > 4.5) reach = max(reach, 98.0 * (logInv - 10.381482));
  float rad = max(sqrt(max(reach, 0.0)) + 0.05, 0.55);
  vRad2 = rad * rad;
  vInvCoreLog2 = 1.44269504 / core;
  vPeak = peak;
  vLight = light;
  gl_Position = vec4(clip.xy, 0.0, clip.z);
  gl_PointSize = 2.0 * rad * uPixel;
}

// A star keeps the same band when the catalogue changes tile order or the lens splits the image.
uniform vec3 uPulse;                   // bass, treble, signed recoil
void star(vec3 clip, vec3 light, vec3 position, float travel)
{
  float soft = 0.0;
  if (dot(uPulse, uPulse) > 1e-7 && clip.z > 0.0 && abs(clip.x) < clip.z * 1.25 && abs(clip.y) < clip.z * 1.25)
  {
    uvec3 bits = floatBitsToUint(position);
    uint id = (bits.x ^ (bits.y * 1664525u) ^ (bits.z * 1013904223u)) * 2246822519u;
    vec2 band = vec2(id >> 16, id & 65535u) * (1.0 / 65535.0);
    float bass = smoothstep(0.50, 0.94, band.x);
    float high = smoothstep(0.58, 0.97, 1.0 - band.x);
    float pulse = (uPulse.x * bass + uPulse.y * high) * (0.42 + 0.88 * band.y);
    float peak = max(light.r, max(light.g, light.b));
    // Keep the original visibility threshold so faint stars never pop at a tile boundary.
    pulse *= smoothstep(uSeen, 0.012 + uSeen, peak);
    clip.xy *= 1.0 + travel * uPulse.z * (0.005 + 0.047 * bass) * (0.3 + 0.7 * band.y);
    light *= 1.0 + pulse * (6.0 + 0.4 / (peak + 0.002));
    soft = min(1.85, pulse * 1.45);
  }
  place(clip, light, soft);
}
