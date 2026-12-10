#version 300 es
precision highp float;
uniform sampler2D uAtlas;              // r: crisp glyph coverage, g: soft dark halo
uniform sampler2D uScene;              // scene linear light with mipmaps
uniform vec4 uColour;                  // rgb, base alpha * clockFade
uniform vec3 uAdapt;                   // exposure, clockFade, lift ceiling
in vec2 vUv;
in vec2 vScreen;
out vec4 fragment;
void main()
{
  vec2 cov = texture(uAtlas, vUv).rg;
  // Coarse neighborhood brightness behind the clock (mip 4 ~ 16px box): smooth, zero star flicker.
  vec3 sceneLight = textureLod(uScene, vScreen, 4.0).rgb;
  vec3 shown = 1.0 - exp(-uAdapt.x * sceneLight);
  float bg = max(shown.r, max(shown.g, shown.b));
  float bright = smoothstep(0.05, 0.38, bg);
  float baseA = uColour.a;
  float fgA = mix(baseA, min(uAdapt.z * uAdapt.y, max(baseA, baseA * 2.45)), bright) * cov.r;
  float shadowA = 0.78 * bright * cov.g * uAdapt.y;
  // Premultiplied white glyph OVER soft black halo: invisible on black space (bright = 0 -> shadowA = 0).
  fragment = vec4(uColour.rgb * fgA, fgA + shadowA * (1.0 - fgA));
}
