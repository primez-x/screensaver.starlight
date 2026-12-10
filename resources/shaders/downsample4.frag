#version 300 es
precision mediump float;
// Exact 4x4 box downsample in one pass (four hardware-bilinear 2x2 taps) from 1080p scene to 480x270.
uniform sampler2D uSource;
uniform highp vec2 uOffset;            // 1 / sceneWidth, 1 / sceneHeight
in highp vec2 vUv;
out vec4 fragment;
void main()
{
  vec4 sum = texture(uSource, vUv + vec2(-uOffset.x, -uOffset.y))
           + texture(uSource, vUv + vec2( uOffset.x, -uOffset.y))
           + texture(uSource, vUv + vec2(-uOffset.x,  uOffset.y))
           + texture(uSource, vUv + vec2( uOffset.x,  uOffset.y));
  fragment = sum * 0.25;
}
