#version 300 es
precision mediump float;
// Fragment shader for the polar lensed sky mesh: single cubemap fetch and pure FP16 colour shift (zero log2/exp2).
uniform samplerCube uSky;
uniform vec2 uGain;                    // display gain of the sky texture, fade
in highp vec3 vSource;
in mediump vec3 vShift;
in highp float vGain;
out vec4 fragment;
// STARLIGHT_COMMON
void main()
{
  vec3 shown = clamp(texture(uSky, vSource).rgb * uGain.x, 0.0, 0.34);
  vec3 scene = skyLight(shown);
  float peak = max(scene.r, max(scene.g, scene.b));
  vec3 tinted = scene * vShift;
  float tintedPeak = max(tinted.r, max(tinted.g, tinted.b));
  if (tintedPeak > 0.0) scene = tinted * (peak / tintedPeak);
  highp float g2 = vGain * vGain;
  float boost = float(min(g2 * g2, 60.0));
  fragment = vec4(scene * (boost * uGain.y), 1.0);
}
