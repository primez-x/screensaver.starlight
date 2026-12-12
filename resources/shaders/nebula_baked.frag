#version 300 es
precision mediump float;
precision mediump sampler3D;
// Sparse 256^3 brick-atlas emission nebula: 32^3 L2-resident indirection + exact box-to-box empty-space skip,
// precomputed voxel ray increments, and native exp2() attenuation.
uniform highp sampler3D uInd;          // 32^3 RGBA8: empty=(skipDist,0,0,0), occupied=(ax,ay,az,scaleCode)
uniform sampler3D uBricks;             // packed 9^3-padded RGBA8 bricks: linear rgb/scale, linear ext/extMax
uniform highp mat3 uCamera;
uniform highp vec2 uTan;
uniform highp vec3 uEye;               // camera position from the nebula centre
uniform highp mat3 uTurn;              // nebula orientation: sky direction to nebula direction
uniform highp vec4 uLook;              // light gain, dust strength, extMax, march steps
uniform highp vec4 uAtlas;             // half-size H, 1/atlasW, 1/atlasH, 1/atlasD
uniform float uShare;
uniform highp vec2 uScale;             // 255 / scaleStep, scaleBias / scaleStep
in highp vec2 vNdc;
out vec4 fragment;
const float LOG2E = 1.44269504;
void main()
{
  highp vec3 d = uTurn * normalize(uCamera * vec3(vNdc * uTan, 1.0));
  highp vec3 o = uEye;
  highp float radius = uAtlas.x;
  highp float b = dot(o, d), c = dot(o, o) - radius * radius, h = b * b - c;
  highp float near = max(-b - sqrt(max(h, 0.0)), 0.0), far = -b + sqrt(max(h, 0.0));
  if (h <= 0.0 || far <= near)
  {
    fragment = vec4(0.0);
    return;
  }
  highp float steps = uLook.w, stride = (far - near) / steps;
  highp float invStride = 1.0 / max(stride, 1e-6);
  highp float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
  highp float toVox = 128.0 / radius;
  highp vec3 vfStart = (o + d * (near + jitter * stride)) * toVox + 128.0;
  highp vec3 vfStep = d * (stride * toVox);
  highp float worldSpanInvStride = (2.0 * radius) * invStride;
  highp float gainStep = stride * uLook.x;
  vec3 extMulLog2 = (-float(uLook.y * uLook.z * stride) * LOG2E) * vec3(0.75, 1.0, 1.35);
  highp vec3 light = vec3(0.0);
  vec3 through = vec3(1.0);
  highp float i = 0.0;
  for (int iter = 0; iter < 64; ++iter)
  {
    if (i >= steps) break;
    highp vec3 vf = clamp(vfStart + vfStep * i, vec3(0.0), vec3(255.999));
    ivec3 bi = ivec3(vf * 0.125);
    vec4 ind = texelFetch(uInd, bi, 0);
    if (ind.a == 0.0)
    {
      i += max(1.0, floor(ind.r * worldSpanInvStride));
      continue;
    }
    highp vec3 slot = floor(ind.rgb * 255.0 + 0.5);
    highp vec3 loc = vf - vec3(bi) * 8.0;
    highp vec3 uv = (slot * 9.0 + loc + 0.5) * uAtlas.yzw;
    vec4 s = textureLod(uBricks, uv, 0.0);
    highp float scale = exp2(ind.a * uScale.x - uScale.y);
    light += through * (s.rgb * (scale * gainStep));
    through *= exp2(extMulLog2 * s.a);
    if (through.g < 0.01) break;
    i += 1.0;
  }
  fragment = vec4(light, uShare * (1.0 - through.g));
}
