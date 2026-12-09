#version 300 es
precision highp float;
// Scales a small target up to the scene.
uniform sampler2D uSource;
in vec2 vUv;
out vec4 fragment;
void main()
{
  fragment = texture(uSource, vUv);
}
