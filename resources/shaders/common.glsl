// Linear light to the sRGB display curve (single sqrt + degree-5 polynomial, max error 0.41 of 255 levels, zero pow()).
vec3 display(vec3 x)
{
  vec3 c = clamp(x, 0.0, 1.0);
  vec3 s = sqrt(c);
  vec3 hi = -0.036237 + s * (1.455641 + s * (-1.08367 + s * (1.334683 + s * (-0.945157 + 0.274896 * s))));
  return mix(12.92 * c, hi, step(vec3(0.0031308), c));
}
// sRGB display value to linear light (sqrt basis for t^2.4, max relative error 0.12% across [0.04045, 1], zero pow()).
vec3 linearFromSrgb(vec3 c)
{
  vec3 t = max((c + 0.055) * (1.0 / 1.055), vec3(0.0));
  vec3 s = sqrt(t);
  vec3 hi = (t * t) * (0.057288 + 1.169574 * s - 0.315658 * t + 0.088976 * (s * t));
  return mix(c * (1.0 / 12.92), hi, step(vec3(0.04045), c));
}
// Direct sRGB sky texel (<= 0.34) to scene linear light -log(1 - linearFromSrgb(x)), max error 0.05 of 255 levels.
vec3 skyLight(vec3 x)
{
  return x * (0.062185 + x * (0.236321 + x * (1.709825 - 1.231002 * x)));
}
// Ordered noise against banding; light below half a step stays exactly black for OLED panels.
// Keep screen coordinate hash explicitly highp so mediump callers preserve smooth dithering at 1920x1080.
vec3 finish(vec3 c)
{
  highp float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5;
  return (c + noise * (1.0 / 255.0)) * step(0.5 / 255.0, max(c.r, max(c.g, c.b)));
}
