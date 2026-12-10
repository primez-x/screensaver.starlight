#version 300 es
precision highp float;
// Scene light to the screen: combined glow of bright light, exposure curve, display curve and dither.
// Exposure math and OLED cutoff stay FP32; display curve runs in 3-SFU sqrt polynomial.
uniform sampler2D uScene, uGlow;
uniform vec3 uTone;                    // exposure, unused, 1 for the light meter
in vec2 vUv;
out vec4 fragment;
// STARLIGHT_COMMON
void main()
{
  vec3 light = texture(uScene, vUv).rgb + texture(uGlow, vUv).rgb;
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
