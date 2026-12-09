#version 300 es
precision highp float;
precision highp sampler3D;
// Thin dust that reflects the light of nearby stars: the blue haze of a young star cluster. Lengths
// are cloud radii. This shader is the reference form; the add-on draws the baked volume.
uniform sampler3D uVolume;           // three channels of tiling cloud noise, mean 0.5
uniform mat3 uCamera;
uniform vec2 uTan;
uniform vec3 uEye;                   // camera position from the cloud centre
uniform vec4 uLamp[8];               // stars that light the dust: position, power
uniform int uLamps;
uniform vec4 uLook;                  // light gain, fibre direction strength, cloud seed offset, march steps
uniform vec3 uShine;                 // colour of the reflected starlight
in vec2 vNdc;
out vec4 fragment;
// Dust density at `p`: sheets of fine parallel fibres, thinning toward the edge of the cloud.
float dust(vec3 p)
{
  vec3 q = p + uLook.z;
  vec3 bend = texture(uVolume, q * 0.23).rgb - 0.5;
  q += 0.5 * bend;
  // Stretch the noise along one direction: the dust lies in long streaks.
  vec3 along = normalize(vec3(0.8, 0.5, 0.33));
  vec3 squeezed = q - along * dot(q, along) * uLook.y;
  float sheets = texture(uVolume, squeezed * 0.9).r;
  float fibres = 1.0 - abs(2.0 * texture(uVolume, squeezed * 3.1 + 0.31).g - 1.0);
  float fine = texture(uVolume, squeezed * 9.7 + 0.7).b;
  float r = length(p);
  float d = (sheets - 0.51) * 5.0 + (fibres - 0.70) * 1.9 + (fine - 0.5) * 0.6 - 2.4 * smoothstep(0.45, 1.0, r);
  return clamp(d, 0.0, 1.0);
}
void main()
{
  vec3 d = normalize(uCamera * vec3(vNdc * uTan, 1.0));
  vec3 o = uEye;
  float b = dot(o, d), c = dot(o, o) - 1.0, h = b * b - c;
  float near = max(-b - sqrt(max(h, 0.0)), 0.0), far = -b + sqrt(max(h, 0.0));
  if (h <= 0.0 || far <= near)
  {
    fragment = vec4(0.0);
    return;
  }
  float steps = uLook.w, stride = (far - near) / steps;
  float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
  vec3 light = vec3(0.0);
  float through = 1.0;
  for (float i = 0.0; i < steps; i += 1.0)
  {
    vec3 p = o + d * (near + (i + jitter) * stride);
    float gas = dust(p);
    if (gas <= 0.001) continue;
    // Each star lights the dust by the inverse square of the distance; small grains scatter forward.
    float lit = 0.0;
    for (int k = 0; k < uLamps; ++k)
    {
      vec3 away = p - uLamp[k].xyz;
      float range2 = dot(away, away) + 0.0012;
      float forward = 0.6 + 0.9 * pow(max(dot(normalize(away), d), 0.0), 3.0);
      lit += uLamp[k].w * forward / range2;
    }
    light += through * uShine * (gas * lit * stride * uLook.x);
    through *= exp(-1.2 * gas * stride);
  }
  fragment = vec4(light, 1.0 - through);
}
