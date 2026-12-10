#version 300 es
// A star at a place in space. The camera place sets the direction and the light of the star, so the
// stars drift past as the camera travels. A hole bends the light as the star table says.
layout(location = 0) in vec4 aPlace;   // position in parsecs (sky axes, the Sun at the origin), peak light at 10 parsecs
layout(location = 1) in vec3 aTint;    // linear RGB colour, largest channel 1
uniform vec3 uEye;                     // camera place in parsecs
uniform vec3 uCap;                     // largest light before the hole bends that light: of a star, of a member of the
                                       // star cluster; count of members, the first rows of the star file
uniform vec2 uHide;                    // row of a star that gives way to a disc, share of that star that the disc draws
uniform highp sampler2D uImages;       // star images by source angle. Row 0: primary (angle, gain), secondary (angle, gain); row 1: their energy gains
// STARLIGHT_LENS
// STARLIGHT_POINT
const float PI = 3.14159265;
void main()
{
  vec3 away = aPlace.xyz - uEye;
  float range2 = max(dot(away, away), 1e-8);
  vec3 d = away * inversesqrt(range2);
  float mag = min(aPlace.w * 100.0 / range2, gl_VertexID < int(uCap.z) ? uCap.y : uCap.x);
  if (gl_VertexID == int(uHide.x)) mag *= 1.0 - uHide.y;
  float gain = 1.0;
  int index = 0, next = 0;
  float frac = 0.0;
  if (uPass.w > 0.5)
  {
    float c = clamp(dot(d, uHole), -1.0, 1.0);
    vec3 across = d - c * uHole;
    float s = length(across);
    int last = textureSize(uImages, 0).x - 1;
    float at = sqrt(atan(s, c) / PI) * float(last);
    index = int(at);
    next = min(index + 1, last);
    frac = at - float(index);
    vec4 lens = mix(texelFetch(uImages, ivec2(index, 0), 0), texelFetch(uImages, ivec2(next, 0), 0), frac);
    vec2 image = mix(lens.xy, lens.zw, uPass.x);
    gain = image.y;
    float peak = mag * (gain * uPass.y);
    if (peak <= max(uSeen, 1.5e-4))
    {
      vLight = vec3(0.0); vRadius = 0.0; vInvCore = 1.0; vPeak = 0.0;
      gl_Position = vec4(2.0, 2.0, 2.0, 1.0); gl_PointSize = 1.0;
      return;
    }
    vec3 dir = across / max(s, 1e-9);
    d = cos(image.x) * uHole + (1.0 - 2.0 * uPass.x) * sin(image.x) * dir;
    vec3 clip = uView * d;
    if (clip.z <= 0.0 || abs(clip.x) > clip.z * 1.25 || abs(clip.y) > clip.z * 1.25)
    {
      vLight = vec3(0.0); vRadius = 0.0; vInvCore = 1.0; vPeak = 0.0;
      gl_Position = vec4(2.0, 2.0, 2.0, 1.0); gl_PointSize = 1.0;
      return;
    }
    vec2 energy = mix(texelFetch(uImages, ivec2(index, 1), 0).xy, texelFetch(uImages, ivec2(next, 1), 0).xy, frac);
    vec3 light = shifted(aTint * mag, mix(energy.x, energy.y, uPass.x));
    place(d, light * (gain * uPass.y), 0.0);
    return;
  }
  else if (uPass.x > 0.5)
    gain = 0.0;
  place(d, aTint * (mag * gain * uPass.y), 0.0);
}
