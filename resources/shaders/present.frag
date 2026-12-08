#version 300 es
precision mediump float;
// The sky and the disk arrive in a 10-bit target; this pass scales them to the screen and dithers to 8 bits.
uniform sampler2D uScene;
in vec2 vUv;
out vec4 fragment;
// STARLIGHT_COMMON
void main()
{
  fragment = vec4(finish(texture(uScene, vUv).rgb), 1.0);
}
