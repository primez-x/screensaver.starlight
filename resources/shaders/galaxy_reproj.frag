#version 300 es
precision mediump float;
// Fragment shader for the coarse-mesh galactic plane reprojection: single texture read plus live fade gain.
uniform sampler2D uGalTex;
uniform float uGain;                   // live frame.fade * galaxy.gain
in highp vec2 vUv;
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
  fragment = vec4(g.rgb * uGain, g.a);
}
