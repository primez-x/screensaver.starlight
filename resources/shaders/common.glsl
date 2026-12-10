// Linear light to the sRGB display curve (sqrt basis, max error 0.05 of 255 levels across [0, 1], zero pow()).
vec3 display(vec3 x)
{
  vec3 c = clamp(x, 0.0, 1.0);
  vec3 s1 = sqrt(c);
  vec3 s2 = sqrt(s1);
  vec3 s3 = sqrt(s2);
  vec3 hi = 0.00656 + 0.632576 * s1 + 0.739768 * s2 - 0.362368 * s3 - 0.016554 * c;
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
// Ordered noise against banding; light below half a step stays exactly black for OLED panels.
vec3 finish(vec3 c)
{
  float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5;
  return (c + noise / 255.0) * step(0.5 / 255.0, max(c.r, max(c.g, c.b)));
}
