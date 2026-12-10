#version 300 es
precision highp float;
// Fragment shader for the polar lensed sky mesh: single cubemap fetch and polynomial conversion.
uniform samplerCube uSky;
uniform vec2 uGain;                    // display gain of the sky texture, fade
in vec3 vSource;
in float vGain;
out vec4 fragment;
// STARLIGHT_COMMON
// STARLIGHT_LENS
void main()
{
  vec3 shown = clamp(texture(uSky, vSource).rgb * uGain.x, 0.0, 0.34);
  float g2 = vGain * vGain;
  float boost = min(g2 * g2, 60.0);
  vec3 scene = skyLight(shown);
  if (abs(vGain - 1.0) > 0.005) scene = shifted(scene, vGain);
  fragment = vec4(scene * (boost * uGain.y), 1.0);
}
