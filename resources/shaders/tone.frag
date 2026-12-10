#version 300 es
precision mediump float;
// Scene light to the screen: combined glow of bright light, exposure curve, display curve and dither.
// Exposure and OLED cutoff stay FP32; display curve polynomial and dither blend run in FP16 on Mali-G52.
uniform highp sampler2D uScene;
uniform sampler2D uGlow;
uniform highp vec3 uTone;              // exposure, unused, 1 for the light meter
in highp vec2 vUv;
out vec4 fragment;
// STARLIGHT_COMMON
void main()
{
  highp vec3 light = texture(uScene, vUv).rgb + texture(uGlow, vUv).rgb;
  highp vec3 scaled = uTone.x * light;
  // Since 1 - exp(-x) <= x, pixels below 1.5e-4 always land below the 0.5/255 OLED cutoff (bit-exact early out).
  if (max(scaled.r, max(scaled.g, scaled.b)) < 1.5e-4)
  {
    fragment = uTone.z > 0.5 ? vec4(0.0) : vec4(0.0, 0.0, 0.0, 1.0);
    return;
  }
  highp vec3 shown = 1.0 - exp(-scaled);
  if (uTone.z > 0.5)
  {
    // The largest channel, as the burn-in figures count light. Light below half a display step shows as black.
    highp float level = max(shown.r, max(shown.g, shown.b));
    fragment = vec4(level * step(0.5 / 255.0 / 12.92, level));
  }
  else
    fragment = vec4(finish(display(vec3(shown))), 1.0);
}
