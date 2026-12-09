#version 300 es
precision highp float;
// The far sky seen from any place near the hole. Each pixel looks along an image angle from the
// hole direction; the bend table gives the angle at which that light left the sky.
uniform samplerCube uSky;
uniform highp sampler2D uBend;       // source angle by image angle, log-spaced from the shadow edge
uniform mat3 uCamera;                // columns: right, up, forward (sky coordinates)
uniform vec2 uTan;                   // tangent of half the field of view (x, y)
uniform vec3 uHole;                  // unit direction to the hole
uniform vec4 uLens;                  // shadow angle, ln(first offset), 1 / ln(last / first offset), 1 if a hole bends the sky
uniform vec2 uGain;                  // display gain of the sky texture, fade
in vec2 vNdc;
out vec4 fragment;
// STARLIGHT_LENS
void main()
{
  vec3 d = normalize(uCamera * vec3(vNdc * uTan, 1.0));
  vec3 source = d;
  float seen = 1.0, gain = 1.0;
  if (uLens.w > 0.5)
  {
    float c = dot(d, uHole);
    vec3 across = d - c * uHole;
    float s = length(across);
    float image = atan(s, c);
    if (image <= uLens.x)
      seen = 0.0;
    else
    {
      float at = clamp((log(image - uLens.x) - uLens.y) * uLens.z, 0.0, 1.0);
      // The table is a 32-bit float texture; the boxes do not filter that format, so the shader blends two entries.
      int last = textureSize(uBend, 0).x - 1;
      float place = at * float(last);
      int index = min(int(place), last - 1);
      float angle = mix(texelFetch(uBend, ivec2(index, 0), 0).r, texelFetch(uBend, ivec2(index + 1, 0), 0).r, place - float(index));
      source = cos(angle) * uHole + sin(angle) * (across / max(s, 1e-9));
      gain = arriving(c, s).y;
    }
  }
  // The texture holds display values. Scene light l shows as 1 - exp(-l), so l = -ln(1 - linear).
  vec3 shown = clamp(texture(uSky, source).rgb * uGain.x, 0.0, 0.98);
  vec3 linear = mix(shown / 12.92, pow((shown + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), shown));
  // Surface light grows with the fourth power of the energy gain. The texture holds display values,
  // so this step and the colour shift are approximate; the geometry is exact.
  float boost = min(gain * gain * gain * gain, 60.0);
  fragment = vec4(shifted(-log(1.0 - linear), gain) * (boost * seen * uGain.y), 1.0);
}
