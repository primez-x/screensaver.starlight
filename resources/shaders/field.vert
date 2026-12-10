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
  vec3 light = aTint * min(aPlace.w * 100.0 / range2, gl_VertexID < int(uCap.z) ? uCap.y : uCap.x);
  if (gl_VertexID == int(uHide.x)) light *= 1.0 - uHide.y;
  float gain = 1.0;
  if (uPass.w > 0.5)
  {
    float c = clamp(dot(d, uHole), -1.0, 1.0);
    vec3 across = d - c * uHole;
    // The table is a 32-bit float texture; the boxes do not filter that format, so the shader blends two entries.
    int last = textureSize(uImages, 0).x - 1;
    float at = sqrt(atan(length(across), c) / PI) * float(last);
    int index = int(at), next = min(index + 1, last);
    vec4 lens = mix(texelFetch(uImages, ivec2(index, 0), 0), texelFetch(uImages, ivec2(next, 0), 0), at - float(index));
    vec2 energy = mix(texelFetch(uImages, ivec2(index, 1), 0).xy, texelFetch(uImages, ivec2(next, 1), 0).xy, at - float(index));
    vec2 image = mix(lens.xy, lens.zw, uPass.x);
    vec3 dir = across / max(length(across), 1e-9);
    d = cos(image.x) * uHole + (1.0 - 2.0 * uPass.x) * sin(image.x) * dir;
    gain = image.y;
    light = shifted(light, mix(energy.x, energy.y, uPass.x));
  }
  else if (uPass.x > 0.5)
    gain = 0.0;
  place(d, light * (gain * uPass.y), 0.0);
}
