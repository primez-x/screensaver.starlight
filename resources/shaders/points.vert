#version 300 es
// A point light near the hole, bent as by a point lens, or a free light that no hole bends.
layout(location = 0) in vec4 aSource;  // unit direction (sky coordinates), squared Einstein angle of the lens for that light; negative: a free light
layout(location = 1) in vec3 aLight;   // linear RGB peak light
layout(location = 2) in float aSoft;   // extra blur radius in 1080p pixels
// STARLIGHT_POINT
void main()
{
  vec3 d = aSource.xyz;
  float gain = 1.0;
  if (uPass.w > 0.5 && aSource.w >= 0.0)
  {
    float c = clamp(dot(aSource.xyz, uHole), -1.0, 1.0);
    vec3 e = normalize(aSource.xyz - c * uHole);
    float beta = atan(length(aSource.xyz - c * uHole), c);
    float side = 1.0 - 2.0 * uPass.x;
    // Point lens: theta = (beta +- sqrt(beta^2 + 4 E^2)) / 2, magnification from the same equation.
    float root = sqrt(beta * beta + 4.0 * aSource.w);
    float theta = 0.5 * (beta + side * root);
    float ratio = aSource.w / max(theta * theta, 1e-9);
    gain = min(1.0 / max(abs(1.0 - ratio * ratio), 0.02), 30.0);
    gain *= step(uPass.z, abs(theta)) * (uPass.x > 0.5 ? step(1e-7, aSource.w) : 1.0);
    d = cos(abs(theta)) * uHole + side * sin(abs(theta)) * e;
  }
  else if (uPass.x > 0.5)
    gain = 0.0;
  place(d, aLight * (gain * uPass.y), aSoft);
}
