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
// STARLIGHT_COMMON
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
    // Safe interior shadow skip (> 10 px inside shadow so 2x2 quad derivatives stay valid on the boundary).
    if (image <= uLens.x - 0.01)
    {
      fragment = vec4(0.0, 0.0, 0.0, 1.0);
      return;
    }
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
  vec3 shown = clamp(texture(uSky, source).rgb * uGain.x, 0.0, 0.98);
  vec3 linear = linearFromSrgb(shown);
  float g2 = gain * gain;
  float boost = min(g2 * g2, 60.0);
  vec3 scene = -log(1.0 - linear);
  if (abs(gain - 1.0) > 0.005) scene = shifted(scene, gain);
  fragment = vec4(scene * (boost * seen * uGain.y), 1.0);
}
