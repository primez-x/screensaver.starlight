#version 300 es
precision highp float;
uniform vec3 uTint;
uniform vec2 uBurst;                   // strength, distance of the burst front (masses)
in vec2 vAt;
out vec4 fragment;
// STARLIGHT_COMMON
void main()
{
  float along = abs(vAt.y);
  float width = 0.32 + 0.03 * along;
  float beam = exp(-vAt.x * vAt.x / (2.0 * width * width)) / (1.0 + 0.06 * along);
  // Nothing ahead of the front; the root near the hole comes from the ray-traced disk map.
  float reach = smoothstep(uBurst.y + 1.0, uBurst.y - 6.0, along) * smoothstep(7.0, 17.0, along) * exp(-along / 34.0);
  float knots = 0.55 + 0.45 * pow(0.5 + 0.5 * cos((along - uBurst.y) * 0.55), 3.0);
  float toward = vAt.y > 0.0 ? 1.0 : 0.55;      // the far jet points away and is dimmer
  fragment = vec4(display(1.0 - exp(-uTint * (uBurst.x * 0.42 * beam * reach * knots * toward))), 1.0);
}
