#version 300 es
precision mediump float;
// Scales a small target up to the scene.
uniform sampler2D uSource;
in highp vec2 vUv;
out vec4 fragment;
void main()
{
  fragment = texture(uSource, vUv);
}
