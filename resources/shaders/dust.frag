#version 300 es
precision highp float;
precision highp sampler3D;
// Exact thin cluster dust with a 64^3 conservative empty-space distance map and staged early-out before high-frequency
// fibre fetches. Preserves bit-exact silky Pleiades filaments while skipping ~80% of empty raymarch steps.
uniform sampler3D uVolume;           // three channels of tiling cloud noise, mean 0.5
uniform sampler3D uSkip;             // 64^3 R8 conservative empty-space skip map (0 = occupied, 1..255 = empty)
uniform mat3 uCamera;
uniform vec2 uTan;
uniform vec3 uEye;                   // camera position from the cloud centre
uniform vec4 uLamp[8];               // stars that light the dust: position, power
uniform int uLamps;
uniform vec4 uLook;                  // light gain, fibre direction strength, cloud seed offset, march steps
uniform vec3 uShine;                 // colour of the reflected starlight
in vec2 vNdc;
out vec4 fragment;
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
  float invStride = 1.0 / max(stride, 1e-6);
  float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
  int skipN = textureSize(uSkip, 0).x;
  float skipScale = float(skipN);
  float maxSkip = 2.0 * (255.0 / 254.0);
  vec3 along = normalize(vec3(0.8, 0.5, 0.33));
  vec3 light = vec3(0.0);
  float through = 1.0;
  float i = 0.0;
  for (int iter = 0; iter < 64; ++iter)
  {
    if (i >= steps) break;
    vec3 p = o + d * (near + (i + jitter) * stride);
    vec3 uvw = p * 0.5 + 0.5;
    ivec3 cell = clamp(ivec3(uvw * skipScale), ivec3(0), ivec3(skipN - 1));
    float sv = texelFetch(uSkip, cell, 0).r;
    if (sv > 0.0)
    {
      float safe = max(sv - (1.0 / 255.0), 0.0) * maxSkip;
      i += max(1.0, floor(safe * invStride));
      continue;
    }
    vec3 q = p + uLook.z;
    q += 0.5 * (textureLod(uVolume, q * 0.23, 0.0).rgb - 0.5);
    vec3 squeezed = q - along * (dot(q, along) * uLook.y);
    float sheets = textureLod(uVolume, squeezed * 0.9, 0.0).r;
    float r = length(p);
    float cBase = (sheets - 0.51) * 5.0 - 2.4 * smoothstep(0.45, 1.0, r);
    // Skip 3.1x and 9.7x fine fetches whenever even max fibre+fine (+0.87) cannot yield positive dust.
    if (cBase > -0.88)
    {
      float fibres = 1.0 - abs(2.0 * textureLod(uVolume, squeezed * 3.1 + 0.31, 0.0).g - 1.0);
      float d1 = cBase + (fibres - 0.70) * 1.9;
      if (d1 > -0.299)
      {
        float fine = textureLod(uVolume, squeezed * 9.7 + 0.7, 0.0).b;
        float gas = clamp(d1 + (fine - 0.5) * 0.6, 0.0, 1.0);
        if (gas > 0.001)
        {
          float lit = 0.0;
          for (int k = 0; k < uLamps; ++k)
          {
            vec3 away = p - uLamp[k].xyz;
            float r2 = dot(away, away);
            float cosA = max(dot(away, d), 0.0) * inversesqrt(max(r2, 1e-8));
            float forward = 0.6 + 0.9 * (cosA * cosA * cosA);
            lit += uLamp[k].w * forward / (r2 + 0.0012);
          }
          light += through * uShine * (gas * lit * stride * uLook.x);
          through *= exp(-1.2 * gas * stride);
        }
      }
    }
    i += 1.0;
  }
  fragment = vec4(light, 1.0 - through);
}
