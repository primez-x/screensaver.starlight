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
uniform float uRings;                  // 1 / reach of the music rings in kiloparsecs
out vec2 vUv;
out vec2 vPlace;                       // where the ray meets the plane of the galaxy, from the centre, in units of the reach
out float vClipZ;
void main()
{
  vec2 ndc = aGrid * 2.0 - 1.0;
  vec3 d = uGalactic * normalize(uCamera * vec3(ndc * uTan, 1.0));
  vec3 dCache = d;
  vPlace = (uEye.xy + d.xy * 60.0 - vec2(8.0, 0.0)) * uRings;
  if (uEye.z * d.z < 0.0)
  {
    float dz2 = d.z * d.z;
    float tPlane = clamp((-uEye.z * d.z) / (dz2 + 4e-4), 0.0, 60.0);
    float w = smoothstep(0.0, 0.04, abs(d.z));
    vec3 hit = uEye + d * tPlane;
    vPlace = (hit.xy - vec2(8.0, 0.0)) * uRings;
    vec3 toHit = hit - uCacheEye;
    float len2 = dot(toHit, toHit);
    if (len2 > 1e-8)
    {
      vec3 blended = mix(d, toHit * inversesqrt(len2), w);
      float b2 = dot(blended, blended);
      if (b2 > 1e-8) dCache = blended * inversesqrt(b2);
    }
  }
  vec3 clip = uCacheView * dCache;
  vClipZ = clip.z;
  vUv = clip.z > 0.0 ? (0.5 * (clip.xy / clip.z) + 0.5) : vec2(-1.0);
  gl_Position = vec4(ndc, 0.0, 1.0);
}
