#version 300 es
precision highp float;
// The emission nebula, exact: the gas column to the stars is marched for each sample. Too slow for the boxes;
// this shader is the reference for nebula_baked.frag.
// STARLIGHT_NEBULA
vec4 gasAt(vec3 p)
{
  float gas = density(p, true);
  if (gas <= 0.001) return vec4(0.0);
  vec3 toStar = uStar.xyz - p;
  float column = 0.0;
  for (float j = 0.5; j < 5.0; j += 1.0)
    column += density(p + toStar * (j / 5.0), false);
  return glowOf(p, gas, column * length(toStar) / 5.0);
}
