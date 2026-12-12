#version 300 es
precision mediump float;
uniform sampler2D uAtlas;              // r: text coverage, g: soft black shadow
uniform vec4 uColour;
uniform float uFade;
in vec2 vUv;
out vec4 fragment;
void main()
{
  vec2 coverage = texture(uAtlas, vUv).rg;
  float text = uColour.a * coverage.r;
  float shadow = 0.86 * coverage.g;
  fragment = vec4(uColour.rgb * text, text + shadow * (1.0 - text)) * uFade;
}
