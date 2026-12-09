#version 300 es
precision highp float;
precision highp sampler3D;
// The emission nebula from a baked volume: the light transport of nebula.frag, computed once per
// nebula and stored as an 8-bit volume. Drawn into a small target and scaled up; the gas is soft.
uniform sampler3D uLit;              // rgb: sqrt(glow / 8), a: sqrt(dust / 6), over the cube of half size 1.08
uniform sampler3D uVolume;           // tiling cloud noise for the filaments that the baked volume cannot hold
uniform mat3 uCamera;
uniform vec2 uTan;
uniform vec3 uEye;                   // camera position from the nebula centre
uniform mat3 uTurn;                  // nebula orientation: sky direction to nebula direction
uniform vec4 uLook;                  // light gain, dust strength, cloud seed offset, march steps
in vec2 vNdc;
out vec4 fragment;
void main()
{
  vec3 d = uTurn * normalize(uCamera * vec3(vNdc * uTan, 1.0));
  vec3 o = uEye;
  float b = dot(o, d), c = dot(o, o) - 1.08 * 1.08, h = b * b - c;
  float near = max(-b - sqrt(max(h, 0.0)), 0.0), far = -b + sqrt(max(h, 0.0));
  if (h <= 0.0 || far <= near)
  {
    fragment = vec4(0.0);
    return;
  }
  float steps = uLook.w, stride = (far - near) / steps;
  float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
  vec3 light = vec3(0.0);
  vec3 through = vec3(1.0);
  for (float i = 0.0; i < steps; i += 1.0)
  {
    vec3 p = o + d * (near + (i + jitter) * stride);
    vec4 baked = texture(uLit, p / 2.16 + 0.5);
    if (baked.r + baked.g + baked.b + baked.a <= 0.004) continue;
    // Fine filaments: the tiling noise at a scale below the baked grid, round a mean of 1.
    vec3 q = p + uLook.z;
    float fine = 0.45 + 0.7 * texture(uVolume, q * 3.3 + 0.11).b + 0.4 * texture(uVolume, q * 8.9 + 0.53).r;
    vec3 glow = baked.rgb * baked.rgb * (8.0 * fine);
    float dust = baked.a * baked.a * (6.0 * fine);
    light += through * glow * (stride * uLook.x);
    through *= exp(-uLook.y * dust * stride * vec3(0.75, 1.0, 1.35));
    if (through.g < 0.01) break;
  }
  fragment = vec4(light, 1.0 - through.g);
}
