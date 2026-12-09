#version 300 es
precision highp float;
// The emission nebula with a baked gas column: tools/bake.py marches the column from each place to the star group
// once. Each sample then takes the density from the cloud noise and the column from the volume.
uniform highp sampler3D uColumn;     // gas column over a cube round the nebula centre, bytes on a square-root scale
uniform vec2 uCube;                  // half size of that cube, gas column of texel 255
// STARLIGHT_NEBULA
vec4 gasAt(vec3 p)
{
  float gas = density(p, true);
  if (gas <= 0.001) return vec4(0.0);
  float coded = texture(uColumn, p / (2.0 * uCube.x) + 0.5).r;
  return glowOf(p, gas, coded * coded * uCube.y);
}
