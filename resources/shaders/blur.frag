#version 300 es
precision highp float;
// One direction of a Gaussian blur, for the glow of bright light and for the march of a cloud.
uniform sampler2D uSource;
uniform vec4 uBlur;                    // step in texture coordinates (x, y), sigma in steps, source level
in vec2 vUv;
out vec4 fragment;
void main()
{
  vec4 sum = vec4(0.0);
  float total = 0.0;
  for (int i = -16; i <= 16; ++i)
  {
    float w = exp(-0.5 * float(i * i) / (uBlur.z * uBlur.z));
    sum += w * textureLod(uSource, vUv + uBlur.xy * float(i), uBlur.w);
    total += w;
  }
  fragment = sum / total;
}
