#version 300 es
precision highp float;
// The mean of the light meter as two bytes, a form that every driver can read back.
uniform sampler2D uSource;
out vec4 fragment;
void main()
{
  float mean = clamp(textureLod(uSource, vec2(0.5), 16.0).r, 0.0, 1.0) * 255.0;      // the smallest level holds the mean
  fragment = vec4(floor(mean) / 255.0, fract(mean), 0.0, 1.0);
}
