#version 300 es
precision mediump float;
uniform sampler2D uAtlas;              // r: text coverage, g: soft black shadow
uniform vec3 uColour;
uniform vec2 uOpacity;
uniform float uFade;
in vec2 vUv;
out vec4 fragment;
void main()
{
  vec2 coverage = texture(uAtlas, vUv).rg * uOpacity;
  fragment = vec4(uColour * coverage.r, coverage.r + coverage.g * (1.0 - coverage.r)) * uFade;
}
