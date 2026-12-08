#version 300 es
precision highp float;
// Scene light to the screen: glow of bright light, exposure curve, display curve and dither.
uniform sampler2D uScene, uGlow0, uGlow1, uGlow2, uGlow3;
uniform vec4 uGlow;                    // weight of each glow level
uniform float uExposure;
in vec2 vUv;
out vec4 fragment;
// STARLIGHT_COMMON
void main()
{
  vec3 light = texture(uScene, vUv).rgb + uGlow.x * texture(uGlow0, vUv).rgb + uGlow.y * texture(uGlow1, vUv).rgb
               + uGlow.z * texture(uGlow2, vUv).rgb + uGlow.w * texture(uGlow3, vUv).rgb;
  fragment = vec4(finish(display(1.0 - exp(-uExposure * light))), 1.0);
}
