#version 300 es
precision mediump float;
// Fragment shader for the polar lensed sky mesh: single cubemap fetch and mediump polynomial conversion.
// shifted() in lens.glsl is explicitly highp so FP16 underflow of 1e-9 cannot occur on black pixels.
uniform samplerCube uSky;
uniform vec2 uGain;                    // display gain of the sky texture, fade
in highp vec3 vSource;
in highp float vGain;
out vec4 fragment;
// STARLIGHT_COMMON
// STARLIGHT_LENS
void main()
{
  vec3 shown = clamp(texture(uSky, vSource).rgb * uGain.x, 0.0, 0.34);
  highp float g2 = vGain * vGain;
  float boost = float(min(g2 * g2, 60.0));
  vec3 scene = skyLight(shown);
  if (abs(vGain - 1.0) > 0.005) scene = vec3(shifted(vec3(scene), vGain));
  fragment = vec4(scene * (boost * uGain.y), 1.0);
}
