// Linear light to the sRGB display curve.
vec3 display(vec3 x)
{
  return mix(12.92 * x, 1.055 * pow(max(x, vec3(1e-5)), vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), x));
}
// Ordered noise against banding; light below half a step stays exactly black for OLED panels.
vec3 finish(vec3 c)
{
  float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) - 0.5;
  return (c + noise / 255.0) * step(0.5 / 255.0, max(c.r, max(c.g, c.b)));
}
