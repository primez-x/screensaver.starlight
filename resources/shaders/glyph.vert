#version 300 es
layout(location = 0) in vec4 aGlyph;   // local glyph position relative to clock origin, atlas coordinate
uniform vec2 uOffset;                  // clock origin on the 1920 x 1080 layout
out vec2 vUv;
out vec2 vScreen;
void main()
{
  vUv = aGlyph.zw;
  vec2 pos = aGlyph.xy + uOffset;
  vec2 ndc = vec2(pos.x / 960.0 - 1.0, 1.0 - pos.y / 540.0);
  vScreen = ndc * 0.5 + 0.5;
  gl_Position = vec4(ndc, 0.0, 1.0);
}
