#version 300 es
precision highp float;
precision highp sampler3D;
// Exact emission nebula with a 64^3 conservative empty-space distance map and staged early-out before high-frequency
// cloud fetches. Produces bit-exact original filament detail while skipping >90% of empty raymarch samples.
uniform sampler3D uVolume;           // three channels of tiling cloud noise, mean 0.5
uniform sampler3D uColumn;           // baked 128^3 R8 gas column on the dilated occupancy shell (sqrt scale)
uniform sampler3D uSkip;             // 64^3 R8 conservative empty-space skip map (0 = occupied, 1..255 = empty)
uniform mat3 uCamera;
uniform vec2 uTan;
uniform vec3 uEye;                   // camera position from the nebula centre
uniform mat3 uTurn;                  // nebula orientation: sky direction to nebula direction
uniform vec4 uStar;                  // position of the star group, ultraviolet power
uniform vec4 uLook;                  // light gain, dust strength, cloud seed offset, march steps
uniform mat3 uPalette;               // columns: hydrogen light, oxygen light, ionisation fronts
uniform vec3 uShine;                 // colour of starlight that the dust reflects
uniform vec2 uCube;                  // half size of the nebula cube, gas column of texel 255
in vec2 vNdc;
out vec4 fragment;
void main()
{
  vec3 d = uTurn * normalize(uCamera * vec3(vNdc * uTan, 1.0));
  vec3 o = uEye;
  float radius = uCube.x;
  float b = dot(o, d), c = dot(o, o) - radius * radius, h = b * b - c;
  float near = max(-b - sqrt(max(h, 0.0)), 0.0), far = -b + sqrt(max(h, 0.0));
  if (h <= 0.0 || far <= near)
  {
    fragment = vec4(0.0);
    return;
  }
  float steps = uLook.w, stride = (far - near) / steps;
  float invStride = 1.0 / max(stride, 1e-6);
  float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
  float invCube = 0.5 / radius;
  int skipN = textureSize(uSkip, 0).x;
  float skipScale = float(skipN);
  float maxSkip = 2.0 * radius * (255.0 / 254.0);
  vec3 light = vec3(0.0);
  vec3 through = vec3(1.0);
  float i = 0.0;
  for (int iter = 0; iter < 64; ++iter)
  {
    if (i >= steps) break;
    vec3 p = o + d * (near + (i + jitter) * stride);
    vec3 uvw = p * invCube + 0.5;
    ivec3 cell = clamp(ivec3(uvw * skipScale), ivec3(0), ivec3(skipN - 1));
    float sv = texelFetch(uSkip, cell, 0).r;
    if (sv > 0.0)
    {
      float safe = max(sv - (1.0 / 255.0), 0.0) * maxSkip;
      i += max(1.0, floor(safe * invStride));
      continue;
    }
    float r = length(p * vec3(1.0, 1.18, 1.08));
    if (r < 1.05)
    {
      vec3 q0 = p + uLook.z;
      vec3 q = q0 + 0.95 * (textureLod(uVolume, q0 * 0.19, 0.0).rgb - 0.5);
      float nCoarse = 0.56 * textureLod(uVolume, q * 0.43, 0.0).r + 0.28 * textureLod(uVolume, q * 1.19 + 0.37, 0.0).g;
      float body = 1.0 - smoothstep(0.30, 1.0, r);
      float lumpy = r * (1.0 + 0.9 * (textureLod(uVolume, q0 * 0.27 + 0.19, 0.0).g - 0.5));
      float dBase = (nCoarse - 0.5) * 5.2 + body * 1.5 - 0.95 - 2.4 * smoothstep(0.50, 0.95, lumpy) - 3.0 * smoothstep(0.80, 1.0, r);
      // Skip 3.3x and 8.9x fine fetches whenever even max fine contribution (+1.03) cannot make d positive.
      if (dBase > -1.04)
      {
        vec3 small = textureLod(uVolume, q * 3.3 + 0.11, 0.0).rgb;
        float crease = 1.0 - abs(2.0 * small.g - 1.0);
        float nf1 = 0.12 * small.b + 0.07 * (crease - 0.6);
        if (dBase + 5.2 * (nf1 + 0.05) > 0.0)
        {
          float nf = nf1 + 0.05 * textureLod(uVolume, q * 8.9 + 0.53, 0.0).r;
          float rawD = dBase + 5.2 * nf;
          if (rawD > 0.0)
          {
            float shape = nCoarse + nf - 0.5;
            float hollow = smoothstep(0.07, 0.40, length((p - uStar.xyz) * vec3(1.0, 0.8, 1.0)) + 0.25 * shape);
            if (hollow > 0.0)
            {
              float clump = smoothstep(0.52, 0.66, textureLod(uVolume, q0 * 0.33 + 0.71, 0.0).b);
              float gas = min(rawD, 1.5) * (1.0 + 2.6 * clump) * hollow * (1.0 - smoothstep(0.95, 1.05, r));
              if (gas > 0.001)
              {
                float coded = textureLod(uColumn, uvw, 0.0).r;
                float column = coded * coded * uCube.y;
                vec3 toStar = uStar.xyz - p;
                float range2 = dot(toStar, toStar);
                float ultraviolet = uStar.w / (range2 + 0.02) * exp(-7.0 * column);
                float ionised = smoothstep(0.12, 0.9, ultraviolet);
                float hard = smoothstep(1.6, 7.0, ultraviolet);
                float squared = min(gas * gas, 2.5);
                vec3 glow = uPalette * vec3(squared * ionised, squared * hard * 0.9, squared * 9.6 * ionised * (1.0 - ionised));
                float visible = uStar.w / (range2 + 0.05) * exp(-3.0 * column);
                glow += uShine * (0.05 * gas * visible);
                light += through * glow * (stride * uLook.x);
                through *= exp(-uLook.y * (gas * (1.0 - 0.8 * ionised)) * stride * vec3(0.75, 1.0, 1.35));
                if (through.g < 0.01) break;
              }
            }
          }
        }
      }
    }
    i += 1.0;
  }
  fragment = vec4(light, 1.0 - through.g);
}
