#version 300 es
precision highp float;
// Unlensed Milky Way background when no black hole is active.
uniform samplerCube uSky;
uniform mat3 uCamera;                  // columns: right, up, forward (sky coordinates)
uniform vec2 uTan;                     // tangent of half the field of view (x, y)
uniform vec2 uGain;                    // display gain of the sky texture, fade
in vec2 vNdc;
out vec4 fragment;
// STARLIGHT_COMMON
void main()
{
  vec3 d = normalize(uCamera * vec3(vNdc * uTan, 1.0));
  vec3 shown = clamp(texture(uSky, d).rgb * uGain.x, 0.0, 0.98);
  vec3 linear = linearFromSrgb(shown);
  fragment = vec4(-log(1.0 - linear) * uGain.y, 1.0);
}
