#version 300 es
precision mediump float;
// Combines the four glow pyramid levels at quarter scene resolution so tone.frag reads only two textures at full resolution.
uniform sampler2D uGlow0, uGlow1, uGlow2, uGlow3;
uniform vec4 uGlow;
in highp vec2 vUv;
out vec4 fragment;
void main()
{
  vec3 sum = uGlow.x * texture(uGlow0, vUv).rgb + uGlow.y * texture(uGlow1, vUv).rgb
             + uGlow.z * texture(uGlow2, vUv).rgb + uGlow.w * texture(uGlow3, vUv).rgb;
  fragment = vec4(sum, 1.0);
}
