#version 300 es
precision highp float;
// Scene light to the screen: glow of bright light, exposure curve, display curve and dither.
// The same shader is the light meter of the camera: the display light of the frame before the display curve.
uniform sampler2D uScene, uGlow0, uGlow1, uGlow2, uGlow3;
uniform vec4 uGlow;                    // weight of each glow level
uniform vec3 uTone;                    // exposure, scene level to read, 1 for the light meter
in vec2 vUv;
out vec4 fragment;
// STARLIGHT_COMMON
void main()
{
  vec3 light = textureLod(uScene, vUv, uTone.y).rgb + uGlow.x * texture(uGlow0, vUv).rgb + uGlow.y * texture(uGlow1, vUv).rgb
               + uGlow.z * texture(uGlow2, vUv).rgb + uGlow.w * texture(uGlow3, vUv).rgb;
  vec3 shown = 1.0 - exp(-uTone.x * light);
  if (uTone.z > 0.5)
  {
    // The largest channel, as the burn-in figures count light. Light below half a display step shows as black.
    float level = max(shown.r, max(shown.g, shown.b));
    fragment = vec4(level * step(0.5 / 255.0 / 12.92, level));
  }
  else
    fragment = vec4(finish(display(shown)), 1.0);
}
