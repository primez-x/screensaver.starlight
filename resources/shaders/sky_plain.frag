#version 300 es
precision mediump float;
// Unlensed Milky Way background when no black hole is active (zero log/sqrt/pow).
uniform samplerCube uSky;
uniform highp mat3 uCamera;            // columns: right, up, forward (sky coordinates)
uniform highp vec2 uTan;               // tangent of half the field of view (x, y)
uniform vec2 uGain;                    // display gain of the sky texture, fade
in highp vec2 vNdc;
out vec4 fragment;
// STARLIGHT_COMMON
void main()
{
  highp vec3 d = normalize(uCamera * vec3(vNdc * uTan, 1.0));
  vec3 shown = clamp(texture(uSky, d).rgb * uGain.x, 0.0, 0.34);
  fragment = vec4(skyLight(shown) * uGain.y, 1.0);
}
