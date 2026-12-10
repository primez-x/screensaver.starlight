#version 300 es
layout(location = 0) in vec4 aGlyph;   // position on the 1920 x 1080 layout, atlas coordinate
out vec2 vUv;
out vec2 vScreen;
void main()
{
  vUv = aGlyph.zw;
  vec2 ndc = vec2(aGlyph.x / 960.0 - 1.0, 1.0 - aGlyph.y / 540.0);
  vScreen = ndc * 0.5 + 0.5;
  gl_Position = vec4(ndc, 0.0, 1.0);
}
