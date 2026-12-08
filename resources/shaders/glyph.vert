#version 300 es
layout(location = 0) in vec4 aGlyph;   // position on the 1920 x 1080 layout, atlas coordinate
out vec2 vUv;
void main()
{
  vUv = aGlyph.zw;
  gl_Position = vec4(aGlyph.x / 960.0 - 1.0, 1.0 - aGlyph.y / 540.0, 0.0, 1.0);
}
