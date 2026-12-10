#version 300 es
precision mediump float;
uniform sampler2D uAtlas;              // r: crisp glyph coverage, g: soft dark halo
uniform sampler2D uScene;              // blurred scene light (Glow[1] at 15.75 px sigma)
uniform vec4 uColour;                  // rgb, base alpha * clockFade
uniform highp vec3 uAdapt;             // exposure (0 on black seam), clockFade, lift ceiling
in vec2 vUv;
in vec2 vScreen;
out vec4 fragment;
void main()
{
  vec2 cov = texture(uAtlas, vUv).rg;
  float bright = 0.0;
  if (uAdapt.x > 0.0)
  {
    highp vec3 sceneLight = texture(uScene, vScreen).rgb;
    highp vec3 shown = 1.0 - exp(-uAdapt.x * sceneLight);
    float bg = max(shown.r, max(shown.g, shown.b));
    bright = smoothstep(0.05, 0.38, bg);
  }
  float baseA = uColour.a;
  float fgA = mix(baseA, min(uAdapt.z * uAdapt.y, max(baseA, baseA * 2.45)), bright) * cov.r;
  float shadowA = 0.78 * bright * cov.g * uAdapt.y;
  // Premultiplied glyph OVER soft black halo: invisible on black space (bright = 0 -> shadowA = 0).
  fragment = vec4(uColour.rgb * fgA, fgA + shadowA * (1.0 - fgA));
}
