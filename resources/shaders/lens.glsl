// The camera near the hole: radius, speed of free fall past a hovering observer, radial speed of the
// camera against free fall (outward positive; equal to the second value for a hovering camera), and the
// Lorentz factor of that speed. Free fall from rest at infinity is a frame that stays regular at the horizon.
uniform highp vec4 uFrame;
// Light that arrives from a look direction with cosine `c` and sine `s` against the hole direction:
// impact parameter (x), energy gain of the camera against a far observer (y). x is negative where no
// light from outside arrives. Explicit highp prevents FP16 underflow of 1e-6/1e-9 in mediump shaders.
highp vec2 arriving(highp float c, highp float s)
{
  highp float away = (-c - uFrame.z) / (1.0 + uFrame.z * c);      // outward part of the look direction in free fall
  highp float side = s / (uFrame.w * (1.0 + uFrame.z * c));       // sideways part; from the sine, so small angles keep full precision
  highp float energy = 1.0 + uFrame.y * away;
  if (energy <= 1e-6) return vec2(-1.0, 0.0);
  return vec2(uFrame.x * side, uFrame.w * (1.0 + uFrame.z * away)) / energy;
}
// Colour of light whose frequency changed by the factor `g`: bluer above 1, redder below. The largest channel stays.
highp vec3 shifted(highp vec3 rgb, highp float g)
{
  highp float k = clamp(log2(max(g, 1e-3)), -3.0, 3.0);
  highp vec3 t = rgb * exp2(k * vec3(-0.9, 0.0, 1.1));
  return t * (max(rgb.r, max(rgb.g, rgb.b)) / max(max(t.r, max(t.g, t.b)), 1e-9));
}
