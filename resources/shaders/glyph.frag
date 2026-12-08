#version 300 es
precision mediump float;
uniform sampler2D uAtlas;
uniform vec4 uColour;
in vec2 vUv;
out vec4 fragment;
void main()
{
  fragment = vec4(uColour.rgb, uColour.a * texture(uAtlas, vUv).r);
}
