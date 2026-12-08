#version 300 es
layout(location = 0) in vec2 aCorner;
out vec2 vUv;
void main()
{
  vUv = aCorner * 0.5 + 0.5;
  gl_Position = vec4(aCorner, 0.0, 1.0);
}
