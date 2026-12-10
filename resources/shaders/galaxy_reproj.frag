#version 300 es
precision highp float;
// Reprojects the cached 1080p galaxy target onto the current frame using exact analytic intersection
// with the thin galactic disk plane z = 0 (fading smoothly to rotational projection across the horizon).
// Applies live frame.fade * galaxy.gain every frame so fades stay continuous at 60 fps.
uniform sampler2D uGalTex;             // cached galaxy render (unit gain, 1.12x overscan FOV)
uniform mat3 uCamera;                  // current sky camera [right, up, forward]
uniform vec2 uTan;                     // current tanX, tanY
uniform mat3 uGalactic;                // sky direction to galactic direction
uniform vec3 uEye;                     // current camera position in galactic kpc
uniform vec3 uCacheEye;                // cached camera position in galactic kpc
uniform mat3 uCacheView;               // cached galactic view rows: right/cacheTanX, up/cacheTanY, forward
uniform float uGain;                   // live frame.fade * galaxy.gain
in vec2 vNdc;
out vec4 fragment;
void main()
{
  vec3 d = uGalactic * normalize(uCamera * vec3(vNdc * uTan, 1.0));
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
  if (clip.z <= 0.0)
  {
    fragment = vec4(0.0);
    return;
  }
  vec2 uv = 0.5 * (clip.xy / clip.z) + 0.5;
  if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0)
  {
    fragment = vec4(0.0);
    return;
  }
  vec4 g = texture(uGalTex, uv);
  fragment = vec4(g.rgb * uGain, g.a);
}
