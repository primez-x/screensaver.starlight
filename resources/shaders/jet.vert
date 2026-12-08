#version 300 es
// One jet burst along the disk axis, on a plane through the hole that holds the axis.
layout(location = 0) in vec2 aCorner;  // -1..1
uniform vec3 uHole, uRight, uAxis;
uniform mat3 uView;
uniform vec4 uMap;                     // camera distance, half width, half length (masses)
out vec2 vAt;
void main()
{
  vAt = aCorner * uMap.yz;
  vec3 clip = uView * (uHole * uMap.x + uRight * vAt.x + uAxis * vAt.y);
  gl_Position = vec4(clip.xy, 0.0, clip.z);
}
