#version 300 es
precision mediump float;
uniform samplerCube uSky;
uniform float uGain;
in vec3 vSky;
out vec4 fragment;
void main()
{
  fragment = vec4(texture(uSky, vSky).rgb * uGain, 1.0);
}
