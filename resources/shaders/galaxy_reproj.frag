#version 300 es
precision mediump float;
// Fragment shader for the coarse-mesh galactic plane reprojection: the cached galaxy with the live fade gain,
// and the light that music adds by rings round the centre.
uniform sampler2D uGalTex;
uniform sampler2D uLift;               // extra light of each ring as a share of the light of the model
uniform vec3 uGain;                    // emitted light gain, handover share, gain from the cache to the exposed frame
in highp vec2 vUv;
in highp vec2 vPlace;
in float vClipZ;
out vec4 fragment;
void main()
{
  if (vClipZ <= 0.0 || vUv.x < 0.0 || vUv.x > 1.0 || vUv.y < 0.0 || vUv.y > 1.0)
  {
    fragment = vec4(0.0);
    return;
  }
  vec4 g = texture(uGalTex, vUv);
  // Music lights the stars of the bar and the arms. The dark lanes between the arms stay dark.
  float lit = smoothstep(0.012, 0.06, max(g.g, g.b) * uGain.z);
  fragment = vec4(g.rgb * (uGain.x * (1.0 + lit * texture(uLift, vec2(length(vPlace), 0.5)).r)), g.a * uGain.y);
}
