#version 300 es
// One vertex of the lensed sky: a ring round the hole at image angle theta shows the sky at source angle beta.
layout(location = 0) in vec4 aImage;   // cos theta, sin theta, cos beta, sin beta
layout(location = 1) in vec2 aTurn;    // cos and sin of the angle round the hole
uniform vec3 uHole, uE1, uE2;
uniform mat3 uView;
out vec3 vSky;
void main()
{
  vec3 e = aTurn.x * uE1 + aTurn.y * uE2;
  vSky = aImage.z * uHole + aImage.w * e;
  vec3 clip = uView * (aImage.x * uHole + aImage.y * e);
  gl_Position = vec4(clip.xy, 0.0, clip.z);
}
