#version 300 es
// The disk maps sit on a plane through the hole that faces the camera. Units are hole masses.
layout(location = 0) in vec2 aCorner;  // -1..1
uniform vec3 uHole, uRight, uUp;
uniform mat3 uView;
uniform vec4 uMap;                     // camera distance, half width, half height (masses)
out vec2 vUv;
void main()
{
  vUv = vec2(0.5 + 0.5 * aCorner.x, 0.5 - 0.5 * aCorner.y);   // map row 0 is the top
  vec3 clip = uView * (uHole * uMap.x + uRight * (aCorner.x * uMap.y) + uUp * (aCorner.y * uMap.z));
  gl_Position = vec4(clip.xy, 0.0, clip.z);
}
