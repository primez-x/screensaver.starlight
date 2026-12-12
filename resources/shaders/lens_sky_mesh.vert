#version 300 es
// Polar lens mesh vertex shader for the lensed far sky: evaluates geodesic bend, Doppler boost, and colour shift
// once per mesh vertex (6,322 vertices) instead of per 1080p fragment (2,073,600 pixels). Ring 0 lies on the shadow rim.
layout(location = 0) in vec2 aGrid;    // x: azimuth fraction 0..1, y: radial log fraction 0..1
uniform mat3 uView;                    // rows: right / tanX, up / tanY, forward
uniform vec3 uHole, uHoleX, uHoleY;    // orthonormal basis with uHole along the pole
uniform highp sampler2D uBend;         // source angle by image angle, log-spaced from the shadow edge
uniform vec4 uLens;                    // shadow angle, ln(first offset), 1 / ln((pi - shadow) / first), ln(maxOffset / first)
out vec3 vSource;
out mediump vec3 vShift;
out highp float vGain;
flat out lowp int vShadow;
// STARLIGHT_LENS
const float TAU = 6.28318530718;
void main()
{
  vShadow = aGrid.y < 0.0 ? 1 : 0;
  if (vShadow != 0)
  {
    vec3 centre = uView * uHole;
    gl_Position = vec4(centre.xy, 0.0, centre.z);
    vSource = uHole;
    vShift = vec3(1.0);
    vGain = 0.0;
    return;
  }
  float phi = aGrid.x * TAU;
  float offset = exp(uLens.y + aGrid.y * uLens.w);
  float image = uLens.x + offset;
  float c = cos(image), s = sin(image);
  vec3 e = cos(phi) * uHoleX + sin(phi) * uHoleY;
  vec3 d = c * uHole + s * e;
  float at = clamp((log(offset) - uLens.y) * uLens.z, 0.0, 1.0);
  int last = textureSize(uBend, 0).x - 1;
  float place = at * float(last);
  int index = min(int(place), last - 1);
  float angle = mix(texelFetch(uBend, ivec2(index, 0), 0).r, texelFetch(uBend, ivec2(index + 1, 0), 0).r, place - float(index));
  vSource = cos(angle) * uHole + sin(angle) * e;
  float gain = arriving(c, s).y;
  vGain = gain;
  float k = clamp(log2(max(gain, 1e-3)), -3.0, 3.0);
  vShift = exp2(k * vec3(-0.9, 0.0, 1.1));
  vec3 clip = uView * d;
  gl_Position = vec4(clip.xy, 0.0, clip.z);
}
