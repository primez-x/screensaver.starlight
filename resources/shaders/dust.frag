#version 300 es
precision mediump float;
precision mediump sampler3D;
// Sparse 256^3 brick-atlas cluster dust: precomputed voxel ray increments, native exp2() attenuation,
// and early opacity break.
uniform highp sampler3D uInd;          // 32^3 RGBA8: empty=(skipDist,0,0,0), occupied=(ax,ay,az,255)
uniform sampler3D uBricks;             // packed 9^3-padded R8 density bricks
uniform sampler3D uLight;              // 32^3 RGBA8: r=sqrt(sumA/uLook.y), gba=0.5+0.5*(dirSum/sumA)
uniform highp mat3 uCamera;
uniform highp vec2 uTan;
uniform highp vec3 uEye;               // camera position from the cloud centre
uniform highp vec4 uLook;              // light gain, uLight max sumA, dust share, march steps
uniform vec3 uShine;                   // colour of the reflected starlight
uniform highp vec4 uAtlas;             // half-size H, 1/atlasW, 1/atlasH, 1/atlasD
in highp vec2 vNdc;
out vec4 fragment;
const float LOG2E = 1.44269504;
void main()
{
  highp vec3 d = normalize(uCamera * vec3(vNdc * uTan, 1.0));
  highp vec3 o = uEye;
  highp float b = dot(o, d), c = dot(o, o) - 1.0, h = b * b - c;
  highp float near = max(-b - sqrt(max(h, 0.0)), 0.0), far = -b + sqrt(max(h, 0.0));
  if (h <= 0.0 || far <= near)
  {
    fragment = vec4(0.0);
    return;
  }
  highp float steps = uLook.w, stride = (far - near) / steps;
  highp float twoInvStride = 2.0 / max(stride, 1e-6);
  highp float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
  highp vec3 vfStart = (o + d * (near + jitter * stride)) * 128.0 + 128.0;
  highp vec3 vfStep = d * (stride * 128.0);
  float extMulLog2 = -1.2 * LOG2E * float(stride);
  vec3 dm = vec3(d);
  highp float lightAcc = 0.0;
  float through = 1.0;
  highp float i = 0.0;
  for (int iter = 0; iter < 64; ++iter)
  {
    if (i >= steps) break;
    highp vec3 vf = clamp(vfStart + vfStep * i, vec3(0.0), vec3(255.999));
    ivec3 bi = ivec3(vf * 0.125);
    vec4 ind = texelFetch(uInd, bi, 0);
    if (ind.a == 0.0)
    {
      i += max(1.0, floor(ind.r * twoInvStride));
      continue;
    }
    highp vec3 slot = floor(ind.rgb * 255.0 + 0.5);
    highp vec3 loc = vf - vec3(bi) * 8.0;
    highp vec3 uv = (slot * 9.0 + loc + 0.5) * uAtlas.yzw;
    float gas = textureLod(uBricks, uv, 0.0).r;
    if (gas > 0.002)
    {
      vec4 ir = textureLod(uLight, vf * (1.0 / 256.0), 0.0);
      float i0 = (ir.r * ir.r) * float(uLook.y);
      vec3 wv = ir.gba * 2.0 - 1.0;
      float r = min(length(wv), 1.0);
      float ca = max(dot(wv, dm), 0.0) / max(r, 1e-4);
      float lit = i0 * (0.7125 + 0.9 * r * (ca * ca * ca - 0.125));
      lightAcc += through * (gas * lit);
      through *= exp2(extMulLog2 * gas);
      if (through < 0.01) break;
    }
    i += 1.0;
  }
  fragment = vec4(uShine * (lightAcc * stride * uLook.x), uLook.z * (1.0 - through));
}
