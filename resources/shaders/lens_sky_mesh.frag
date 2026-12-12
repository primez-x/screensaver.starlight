#version 300 es
precision mediump float;
// Fragment shader for the polar lensed sky mesh: single cubemap fetch and pure FP16 colour shift (zero log2/exp2).
uniform samplerCube uSky;
uniform vec2 uGain;                    // display gain of the sky texture, fade
in highp vec3 vSource;
in mediump vec3 vShift;
in highp float vGain;
flat in lowp int vShadow;
out vec4 fragment;
// STARLIGHT_COMMON
void main()
{
  if (vShadow != 0)
  {
    fragment = vec4(0.0, 0.0, 0.0, 1.0);
    return;
  }
  vec3 shown = clamp(texture(uSky, vSource).rgb * uGain.x, 0.0, 0.34);
  highp vec3 scene = vec3(skyLight(shown));
  highp float peak = max(scene.r, max(scene.g, scene.b));
  highp vec3 tinted = scene * vec3(vShift);
  highp float tintedPeak = max(tinted.r, max(tinted.g, tinted.b));
  if (tintedPeak > 1e-9) scene = tinted * (peak / tintedPeak);
  highp float g2 = vGain * vGain;
  highp float boost = min(g2 * g2, 60.0);
  fragment = vec4(min(scene * (boost * float(uGain.y)), vec3(60000.0)), 1.0);
}
