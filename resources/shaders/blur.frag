#version 300 es
precision highp float;
// One direction of a separable Gaussian blur using precomputed hardware-bilinear tap pairs (zero exp() per pixel).
uniform sampler2D uSource;
uniform vec4 uBlur;                    // step in texture coordinates (x, y), center weight, source mip level
uniform vec2 uTaps[8];                 // up to 8 symmetric bilinear tap pairs (offset, weight), covering taps 1..16
uniform int uPairs;
in vec2 vUv;
out vec4 fragment;
void main()
{
  vec4 sum = uBlur.z * textureLod(uSource, vUv, uBlur.w);
  for (int i = 0; i < 8; ++i)
  {
    if (i >= uPairs) break;
    vec2 stepUv = uBlur.xy * uTaps[i].x;
    sum += uTaps[i].y * (textureLod(uSource, vUv + stepUv, uBlur.w) + textureLod(uSource, vUv - stepUv, uBlur.w));
  }
  fragment = sum;
}
