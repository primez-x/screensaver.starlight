#version 300 es
precision mediump float;
precision mediump sampler3D;
// A star seen from close by: bright convection cells between darker lanes, a darker and redder limb,
// and the thin gas round the star. Runs shading in FP16 mediump with highp ray geometry and exp2/log2.
uniform sampler3D uVolume;           // three channels of tiling cloud noise, mean 0.5
uniform highp mat3 uCamera;
uniform highp vec2 uTan;
uniform highp vec3 uCentre;          // star centre from the camera
uniform highp mat3 uSpin;            // sky direction to surface direction: the pattern turns with the star
uniform highp vec4 uSurface;         // cell scale, heat contrast, lane width, slow drift of the cells
uniform vec2 uLimb;                  // darkening and reddening toward the limb
uniform vec3 uHot, uCool;            // light of the cell centres and of the lanes, at the middle of the disc
uniform highp vec4 uOuter;           // gain of the outer gas, fall with distance, streamer contrast, width of the soft limb
uniform vec3 uOuterTint;
uniform highp vec4 uMarks;           // dark spot amount, bright flame amount at the limb, light gain, pixel size at the star in radii
uniform float uShare;                // share of the star that shows: the point of the star field keeps the rest
uniform int uMode;                   // 0: both disc and corona, 1: quarter-res outer corona only, 2: full-res star disc only
in highp vec2 vNdc;
out vec4 fragment;
const float LOG2E = 1.44269504;
void main()
{
  highp vec3 d = normalize(uCamera * vec3(vNdc * uTan, 1.0));
  highp vec3 o = -uCentre;
  highp float b = dot(o, d);
  if (b >= 0.0)
  {
    fragment = vec4(0.0);
    return;
  }
  highp vec3 closest = o - b * d;
  highp float miss = length(closest);
  highp float edge = max(uOuter.w, uMarks.w * 1.5);
  highp vec3 light = vec3(0.0);
  float cover = 0.0;
  if (uMode != 1 && miss < 1.0 + edge)
  {
    highp float inside = sqrt(max(1.0 - min(miss, 1.0) * min(miss, 1.0), 0.0));
    vec3 n = vec3(normalize(closest + d * -inside));
    float m = float(inside);
    vec3 q = mat3(uSpin) * n;
    vec3 flow = vec3(0.0, float(uSurface.w), 0.0);
    vec3 qs = q * float(uSurface.x);
    float large = textureLod(uVolume, qs * 0.37 + flow * 0.3 + 0.21, 0.0).g;
    vec3 bent = q + 0.06 * (textureLod(uVolume, qs * 0.5 + 0.4, 0.0).rgb - 0.5);
    vec3 bs = bent * float(uSurface.x);
    float cells = textureLod(uVolume, bs + flow, 0.0).r;
    float small = textureLod(uVolume, bs * 2.9 + flow * 1.7 + 0.63, 0.0).b;
    float lanes = smoothstep(0.0, float(uSurface.z), abs(cells - 0.5)) * (0.72 + 0.28 * smoothstep(0.0, float(uSurface.z) * 0.8, abs(small - 0.5)));
    float heat = clamp(0.5 + float(uSurface.y) * (lanes - 0.62 + 1.6 * (large - 0.5)), 0.0, 1.0);
    vec3 colour = mix(uCool, uHot, heat);
    if (uMarks.x > 0.0)
    {
      float beltD = (abs(float(q.y)) - 0.33) * (1.0 / 0.16);
      float belt = exp2(-(beltD * beltD) * LOG2E);
      float mark = textureLod(uVolume, q * 2.9 + 0.77, 0.0).r + 0.05 * (small - 0.5);
      float spot = float(uMarks.x) * belt * smoothstep(0.715, 0.745, mark), dark = float(uMarks.x) * belt * smoothstep(0.74, 0.765, mark);
      colour *= mix(vec3(1.0), vec3(0.55, 0.36, 0.2), spot) * (1.0 - 0.8 * dark);
    }
    float limb = 1.0 - uLimb.x * (1.0 - exp2(0.55 * log2(max(m, 1e-4))));
    colour = mix(colour, uCool * 0.8, uLimb.y * exp2(2.2 * log2(max(1.0 - m, 1e-4)))) * limb;
    cover = float(1.0 - smoothstep(1.0 - edge, 1.0 + edge, miss));
    light = vec3(colour * cover);
  }
  if (uMode != 2 && (uMode == 1 ? miss > 1.0 - edge - 0.06 : cover < 1.0))
  {
    highp vec3 out_dir = uSpin * (closest / max(miss, 1e-4));
    highp float height = max(miss - 1.0, 0.0);
    float streamers = textureLod(uVolume, out_dir * 0.9 + 0.3, 0.0).r * 0.6
                    + textureLod(uVolume, out_dir * 3.7 + vec3(0.0, uSurface.w * 0.2, 0.0), 0.0).g * 0.4;
    highp float gas = uOuter.x * exp2(-uOuter.y * log2(1.0 + height) - height * (0.35 * LOG2E)) * max(1.0 + float(uOuter.z) * (streamers - 0.5) * 4.0, 0.05);
    highp vec3 outerLight = vec3(uOuterTint) * gas;
    if (uMarks.y > 0.0)
    {
      float tongue = max(textureLod(uVolume, out_dir * 4.1 + 0.9, 0.0).b - 0.62, 0.0) * 0.14;
      highp float flame = uMarks.y * exp2(-height / max(0.005 + float(tongue), 1e-3) * LOG2E) * step(1.0, miss);
      outerLight += vec3(1.0, 0.22, 0.20) * flame;
    }
    light += (uMode == 1 ? 1.0 : (1.0 - cover)) * outerLight;
  }
  fragment = vec4(light * uMarks.z, cover) * uShare;
}
