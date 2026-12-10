#version 300 es
// Coarse screen grid vertex shader for analytic z = 0 galactic plane reprojection:
// moves the per-pixel ray normalization, plane intersection, and matrix projection from 2M fragments to ~1,600 vertices.
layout(location = 0) in vec2 aGrid;    // 0..1 across screen
uniform mat3 uCamera;                  // current sky camera [right, up, forward]
uniform vec2 uTan;                     // current tanX, tanY
uniform mat3 uGalactic;                // sky direction to galactic direction
uniform vec3 uEye;                     // current camera position in galactic kpc
uniform vec3 uCacheEye;                // cached camera position in galactic kpc
uniform mat3 uCacheView;               // cached galactic view rows: right/cacheTanX, up/cacheTanY, forward
out vec2 vUv;
out float vClipZ;
void main()
{
  vec2 ndc = aGrid * 2.0 - 1.0;
  vec3 d = uGalactic * normalize(uCamera * vec3(ndc * uTan, 1.0));
  vec3 dCache = d;
  if (uEye.z * d.z < 0.0)
  {
    float dz2 = d.z * d.z;
    float tPlane = clamp((-uEye.z * d.z) / (dz2 + 4e-4), 0.0, 60.0);
    float w = smoothstep(0.0, 0.04, abs(d.z));
    vec3 hit = uEye + d * tPlane;
    dCache = normalize(mix(d, normalize(hit - uCacheEye), w));
  }
  vec3 clip = uCacheView * dCache;
  vClipZ = clip.z;
  vUv = clip.z > 0.0 ? (0.5 * (clip.xy / clip.z) + 0.5) : vec2(-1.0);
  gl_Position = vec4(ndc, 0.0, 1.0);
}
