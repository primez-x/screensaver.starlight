#version 300 es
precision highp float;
// Exact average of the 8x8 downsampled light meter via 4x4 hardware-bilinear taps (eliminates glGenerateMipmap).
uniform sampler2D uSource;
out vec4 fragment;
void main()
{
  float acc = 0.0;
  for (int y = 0; y < 4; ++y)
  {
    float v = (float(y) * 2.0 + 1.0) * (1.0 / 8.0);
    acc += texture(uSource, vec2(1.0 / 8.0, v)).r
         + texture(uSource, vec2(3.0 / 8.0, v)).r
         + texture(uSource, vec2(5.0 / 8.0, v)).r
         + texture(uSource, vec2(7.0 / 8.0, v)).r;
  }
  float mean = clamp(acc * (1.0 / 16.0), 0.0, 1.0) * 255.0;
  fragment = vec4(floor(mean) / 255.0, fract(mean), 0.0, 1.0);
}
