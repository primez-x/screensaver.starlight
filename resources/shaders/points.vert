#version 300 es
// A point light near the hole, bent as by a point lens, or a free light that no hole bends.
layout(location = 0) in vec4 aSource;  // unit direction (sky coordinates), squared Einstein angle of the lens for that light; negative: a free light
layout(location = 1) in vec3 aLight;   // linear RGB peak light
layout(location = 2) in float aSoft;   // extra blur radius in 1080p pixels
uniform vec2 uInfall;                 // camera radius in hole masses and logarithmic catalogue index
// STARLIGHT_POINT
void main()
{
  vec3 d = aSource.xyz, light = aLight;
  float lens = aSource.w, soft = aSoft;
  if (uInfall.x > 0.0)
  {
    // Compact knots of illuminated gas inside the last resolved stars. Each index fixes a
    // 3D position. Only the three octaves around the camera need projection.
    int index = int(uInfall.y) + gl_VertexID - 1536;
    uint h = uint(index) * 2654435769u;
    h = (h ^ (h >> 16)) * 2246822519u;
    h ^= h >> 13;
    float z = float(h & 2047u) * (2.0 / 2047.0) - 1.0;
    float phi = float((h >> 11) & 4095u) * (6.2831853 / 4096.0);
    float xy = sqrt(max(0.0, 1.0 - z * z));
    float r = exp2((float(index) - uInfall.y) / 1024.0);
    vec3 position = r * vec3(xy * cos(phi), xy * sin(phi), z);
    vec3 away = position + uHole;
    float dist2 = max(dot(away, away), 1e-7);
    d = away * inversesqrt(dist2);
    float behind = max(0.0, dot(position, uHole));
    lens = 4.0 * behind / (uInfall.x * (1.0 + behind));
    float fade = smoothstep(0.36, 0.68, r) * (1.0 - smoothstep(1.6, 2.8, r));
    float heat = float(h >> 23) * (1.0 / 511.0);
    float flux = min(55.0, (0.28 + 12.0 * heat * heat * heat) / dist2);
    light = mix(vec3(1.0, 0.54, 0.24), vec3(0.48, 0.73, 1.0), float(h & 1u)) * (flux * fade);
    soft = min(1.2, 0.24 * inversesqrt(dist2));
  }
  float gain = 1.0;
  if (uPass.w > 0.5 && lens >= 0.0)
  {
    float c = clamp(dot(d, uHole), -1.0, 1.0);
    vec3 e = normalize(d - c * uHole);
    float beta = atan(length(d - c * uHole), c);
    float side = 1.0 - 2.0 * uPass.x;
    // Point lens: theta = (beta +- sqrt(beta^2 + 4 E^2)) / 2, magnification from the same equation.
    float root = sqrt(beta * beta + 4.0 * lens);
    float theta = 0.5 * (beta + side * root);
    float ratio = lens / max(theta * theta, 1e-9);
    gain = min(1.0 / max(abs(1.0 - ratio * ratio), 0.02), 30.0);
    gain *= step(uPass.z, abs(theta)) * (uPass.x > 0.5 ? step(1e-7, lens) : 1.0);
    d = cos(abs(theta)) * uHole + side * sin(abs(theta)) * e;
  }
  else if (uPass.x > 0.5)
    gain = 0.0;
  place(uView * d, light * (gain * uPass.y), soft);
}
