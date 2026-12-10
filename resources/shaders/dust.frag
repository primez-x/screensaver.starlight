#version 300 es
precision mediump float;
precision mediump sampler3D;
// Sparse 256^3 brick-atlas cluster dust: 32^3 L2-resident indirection + exact box-to-box empty-space skip,
// 9^3-padded R8 density bricks (single 3D fetch per active step) with live forward-scattering starlight.
uniform highp sampler3D uInd;          // 32^3 RGBA8: empty=(skipDist,0,0,0), occupied=(ax,ay,az,255)
uniform sampler3D uBricks;             // packed 9^3-padded R8 density bricks
uniform highp mat3 uCamera;
uniform highp vec2 uTan;
uniform highp vec3 uEye;               // camera position from the cloud centre
uniform highp vec4 uLamp[8];           // stars that light the dust: position, power
uniform int uLamps;
uniform highp vec4 uLook;              // light gain, unused, unused, march steps
uniform vec3 uShine;                   // colour of the reflected starlight
uniform highp vec4 uAtlas;             // half-size H, 1/atlasW, 1/atlasH, 1/atlasD
in highp vec2 vNdc;
out vec4 fragment;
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
  highp float invStride = 1.0 / max(stride, 1e-6);
  highp float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
  highp float lightAcc = 0.0;
  float through = 1.0;
  highp float i = 0.0;
  for (int iter = 0; iter < 64; ++iter)
  {
    if (i >= steps) break;
    highp vec3 p = o + d * (near + (i + jitter) * stride);
    highp vec3 vf = clamp((p * 0.5 + 0.5) * 256.0, vec3(0.0), vec3(255.999));
    ivec3 bi = ivec3(vf * 0.125);
    vec4 ind = texelFetch(uInd, bi, 0);
    if (ind.a == 0.0)
    {
      highp float safe = ind.r * 2.0;
      i += max(1.0, floor(safe * invStride));
      continue;
    }
    highp vec3 slot = floor(ind.rgb * 255.0 + 0.5);
    highp vec3 loc = vf - vec3(bi) * 8.0;
    highp vec3 uv = (slot * 9.0 + loc + 0.5) * uAtlas.yzw;
    float gas = textureLod(uBricks, uv, 0.0).r;
    if (gas > 0.001)
    {
      highp float lit = 0.0;
      for (int k = 0; k < uLamps; ++k)
      {
        highp vec3 away = p - uLamp[k].xyz;
        highp float r2 = dot(away, away);
        highp float cosA = max(dot(away, d), 0.0) * inversesqrt(max(r2, 1e-6));
        highp float forward = 0.6 + 0.9 * (cosA * cosA * cosA);
        lit += uLamp[k].w * forward / (r2 + 0.0012);
      }
      lightAcc += through * (gas * lit);
      through *= exp(-1.2 * gas * stride);
    }
    i += 1.0;
  }
  fragment = vec4(uShine * (lightAcc * stride * uLook.x), 1.0 - through);
}
