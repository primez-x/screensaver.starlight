#version 300 es
precision mediump float;
// Fuses Level 0 vertical Gaussian blur with the 4-level glow sum in one 480x270 pass (eliminates one full FBO pass).
uniform sampler2D uGlow0, uGlow1, uGlow2, uGlow3;
uniform vec4 uGlow;
uniform highp vec4 uVBlur;             // stepY, centerWeight, tap0Offset, tap0Weight
uniform highp vec2 uVTap1;             // tap1Offset, tap1Weight (0 when 1 pair suffices)
in highp vec2 vUv;
out vec4 fragment;
void main()
{
  vec3 g0 = float(uVBlur.y) * texture(uGlow0, vUv).rgb;
  highp vec2 d0 = vec2(0.0, uVBlur.x * uVBlur.z);
  // Weight each tap before the sum, as in downsample4.frag.
  g0 += float(uVBlur.w) * texture(uGlow0, vUv + d0).rgb + float(uVBlur.w) * texture(uGlow0, vUv - d0).rgb;
  if (uVTap1.y > 0.0)
  {
    highp vec2 d1 = vec2(0.0, uVBlur.x * uVTap1.x);
    g0 += float(uVTap1.y) * texture(uGlow0, vUv + d1).rgb + float(uVTap1.y) * texture(uGlow0, vUv - d1).rgb;
  }
  vec3 sum = uGlow.x * g0 + uGlow.y * texture(uGlow1, vUv).rgb
             + uGlow.z * texture(uGlow2, vUv).rgb + uGlow.w * texture(uGlow3, vUv).rgb;
  fragment = vec4(sum, 1.0);
}
