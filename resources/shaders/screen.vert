#version 300 es
// A quad over the whole target. vNdc runs from -1 to 1 with y up.
layout(location = 0) in vec2 aCorner;
out vec2 vNdc;
out vec2 vUv;
void main()
{
  vNdc = aCorner;
  vUv = aCorner * 0.5 + 0.5;
  gl_Position = vec4(aCorner, 0.0, 1.0);
}
