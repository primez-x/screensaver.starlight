#version 300 es
precision highp float;
// A star seen from close by: bright convection cells between darker lanes, a darker and redder limb,
// and the thin gas round the star. Lengths are star radii.
uniform highp sampler3D uVolume;     // three channels of tiling cloud noise, mean 0.5
uniform mat3 uCamera;
uniform vec2 uTan;
uniform vec3 uCentre;                // star centre from the camera
uniform mat3 uSpin;                  // sky direction to surface direction: the pattern turns with the star
uniform vec4 uSurface;               // cell scale, heat contrast, lane width, slow drift of the cells
uniform vec2 uLimb;                  // darkening and reddening toward the limb
uniform vec3 uHot, uCool;            // light of the cell centres and of the lanes, at the middle of the disc
uniform vec4 uOuter;                 // gain of the outer gas, fall with distance, streamer contrast, width of the soft limb
uniform vec3 uOuterTint;
uniform vec4 uMarks;                 // dark spot amount, bright flame amount at the limb, light gain, pixel size at the star in radii
uniform float uShare;                // share of the star that shows: the point of the star field keeps the rest
uniform int uMode;                   // 0: both disc and corona, 1: half-res outer corona only, 2: full-res star disc only
in vec2 vNdc;
out vec4 fragment;
void main()
{
  vec3 d = normalize(uCamera * vec3(vNdc * uTan, 1.0));
  vec3 o = -uCentre;
  float b = dot(o, d);
  if (b >= 0.0)
  {
    fragment = vec4(0.0);
    return;
  }
  vec3 closest = o - b * d;            // the point of the ray nearest to the star centre
  float miss = length(closest);        // 1 at the limb
  float edge = max(uOuter.w, uMarks.w * 1.5);
  vec3 light = vec3(0.0);
  float cover = 0.0;
  if (uMode != 1 && miss < 1.0 + edge)
  {
    float inside = sqrt(max(1.0 - min(miss, 1.0) * min(miss, 1.0), 0.0));
    vec3 n = normalize(closest + d * -inside);
    float m = inside;                  // cosine of the angle between the surface and the view
    vec3 q = uSpin * n;
    // Convection: a web of dark lanes round bright cells, at two sizes that drift slowly.
    vec3 flow = vec3(0.0, uSurface.w, 0.0);
    mediump float large = texture(uVolume, q * uSurface.x * 0.37 + flow * 0.3 + 0.21).g;
    vec3 bent = q + 0.06 * (texture(uVolume, q * uSurface.x * 0.5 + 0.4).rgb - 0.5);
    mediump float cells = texture(uVolume, bent * uSurface.x + flow).r;
    mediump float small = texture(uVolume, bent * uSurface.x * 2.9 + flow * 1.7 + 0.63).b;
    mediump float lanes = smoothstep(0.0, uSurface.z, abs(cells - 0.5)) * (0.72 + 0.28 * smoothstep(0.0, uSurface.z * 0.8, abs(small - 0.5)));
    mediump float heat = clamp(0.5 + uSurface.y * (lanes - 0.62 + 1.6 * (large - 0.5)), 0.0, 1.0);
    mediump vec3 colour = mix(uCool, uHot, heat);
    if (uMarks.x > 0.0)
    {
      // Dark spots in two belts round the equator.
      mediump float beltD = (abs(q.y) - 0.33) * (1.0 / 0.16);
      mediump float belt = exp(-(beltD * beltD));
      mediump float mark = texture(uVolume, q * 2.9 + 0.77).r + 0.05 * (small - 0.5);
      mediump float spot = uMarks.x * belt * smoothstep(0.715, 0.745, mark), dark = uMarks.x * belt * smoothstep(0.74, 0.765, mark);
      colour *= mix(vec3(1.0), vec3(0.55, 0.36, 0.2), spot) * (1.0 - 0.8 * dark);
    }
    // The limb is darker and redder: the view ends higher up in cooler gas.
    mediump float limb = 1.0 - uLimb.x * (1.0 - pow(max(m, 1e-4), 0.55));
    colour = mix(colour, uCool * 0.8, uLimb.y * pow(max(1.0 - m, 1e-4), 2.2)) * limb;
    cover = 1.0 - smoothstep(1.0 - edge, 1.0 + edge, miss);
    light = colour * cover;
  }
  if (uMode != 2 && (uMode == 1 ? miss > 1.0 - edge - 0.06 : cover < 1.0))
  {
    // Outer gas: light falls with the distance from the surface; streamers follow the direction from the centre.
    vec3 out_dir = uSpin * (closest / max(miss, 1e-4));
    float height = max(miss - 1.0, 0.0);
    float streamers = texture(uVolume, out_dir * 0.9 + 0.3).r * 0.6 + texture(uVolume, out_dir * 3.7 + vec3(0.0, uSurface.w * 0.2, 0.0)).g * 0.4;
    float gas = uOuter.x * pow(1.0 + height, -uOuter.y) * exp(-height * 0.35) * max(1.0 + uOuter.z * (streamers - 0.5) * 4.0, 0.05);
    vec3 outerLight = uOuterTint * gas;
    if (uMarks.y > 0.0)
    {
      // Flames at the limb: tongues of glowing gas where the noise is high.
      float tongue = max(texture(uVolume, out_dir * 4.1 + 0.9).b - 0.62, 0.0) * 0.14;
      float flame = uMarks.y * exp(-height / max(0.005 + tongue, 1e-3)) * step(1.0, miss);
      outerLight += vec3(1.0, 0.22, 0.20) * flame;
    }
    light += (uMode == 1 ? 1.0 : (1.0 - cover)) * outerLight;
  }
  fragment = vec4(light * uMarks.z, cover) * uShare;
}
