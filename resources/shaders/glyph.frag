#version 300 es
precision mediump float;
uniform sampler2D uAtlas;              // r: crisp glyph coverage, g: soft dark halo
uniform sampler2D uScene;              // blurred scene light (Glow[1] at 15.75 px sigma)
uniform highp sampler2D uDetail;      // 8 x 8 scene average before the wide blur
uniform vec4 uColour;                  // rgb, base alpha * clockFade
uniform highp vec3 uAdapt;             // exposure (0 on black seam), clockFade, lift ceiling
in vec2 vUv;
in highp vec2 vScreen;
out vec4 fragment;
void main()
{
  vec2 cov = texture(uAtlas, vUv).rg;
  float bright = 0.0, detail = 0.0;
  if (uAdapt.x > 0.0)
  {
    highp vec3 sceneLight = texture(uScene, vScreen).rgb;
    highp vec3 shown = 1.0 - exp(-uAdapt.x * sceneLight);
    float bg = max(shown.r, max(shown.g, shown.b));
    bright = smoothstep(0.05, 0.38, bg);
    // Thin rings can vanish in the wide blur. Use the smaller average near the strokes.
    highp vec3 light = texture(uDetail, vScreen).rgb;
    detail = smoothstep(0.006, 0.065, uAdapt.x * max(light.r, max(light.g, light.b)));
  }
  float baseA = uColour.a;
  bright = max(bright, 0.48 * detail);
  float fgA = mix(baseA, min(uAdapt.z * uAdapt.y, max(baseA, baseA * 2.45)), bright) * cov.r;
  float shield = detail * smoothstep(0.13, 0.72, cov.g);
  float shadowA = max(0.78 * bright * cov.g, 0.85 * shield) * uAdapt.y;
  fragment = vec4(uColour.rgb * fgA, fgA + shadowA * (1.0 - fgA));
}
