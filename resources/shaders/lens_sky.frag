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
// The camera near the hole: radius, speed of free fall past a hovering observer, radial speed of the
// camera against free fall (outward positive; equal to the second value for a hovering camera), and the
// Lorentz factor of that speed. Free fall from rest at infinity is a frame that stays regular at the horizon.
uniform vec4 uFrame;
// Light that arrives from a look direction with cosine `c` and sine `s` against the hole direction:
// impact parameter (x), energy gain of the camera against a far observer (y). x is negative where no
// light from outside arrives.
vec2 arriving(float c, float s)
{
  float away = (-c - uFrame.z) / (1.0 + uFrame.z * c);      // outward part of the look direction in free fall
  float side = s / (uFrame.w * (1.0 + uFrame.z * c));       // sideways part; from the sine, so small angles keep full precision
  float energy = 1.0 + uFrame.y * away;
  if (energy <= 1e-6) return vec2(-1.0, 0.0);
  return vec2(uFrame.x * side, uFrame.w * (1.0 + uFrame.z * away)) / energy;
}
// Colour of light whose frequency changed by the factor `g`: bluer above 1, redder below. The largest channel stays.
vec3 shifted(vec3 rgb, float g)
{
  float k = clamp(log2(max(g, 1e-3)), -3.0, 3.0);
  vec3 t = rgb * exp2(k * vec3(-0.9, 0.0, 1.1));
  return t * (max(rgb.r, max(rgb.g, rgb.b)) / max(max(t.r, max(t.g, t.b)), 1e-9));
}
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
