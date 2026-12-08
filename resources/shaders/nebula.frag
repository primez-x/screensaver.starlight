#version 300 es
precision highp float;
precision highp sampler3D;
// An emission nebula round a group of hot stars. Lengths are nebula radii. The gas glows where the
// ultraviolet light of the stars reaches the gas; dense cold clumps stay dark and show bright rims.
uniform sampler3D uVolume;           // three channels of tiling cloud noise, mean 0.5
uniform mat3 uCamera;
uniform vec2 uTan;
uniform vec3 uEye;                   // camera position from the nebula centre
uniform mat3 uTurn;                  // nebula orientation: sky direction to nebula direction
uniform vec4 uStar;                  // position of the star group, ultraviolet power
uniform vec4 uLook;                  // light gain, dust strength, cloud seed offset, march steps
uniform mat3 uPalette;               // columns: colour of hydrogen light, of oxygen light, of the ionisation fronts
uniform vec3 uShine;                 // colour of starlight that the dust reflects
in vec2 vNdc;
out vec4 fragment;
// Cloud shape at `p`, about -0.5 to 0.5. `fine` adds the small filaments.
float clouds(vec3 p, bool fine)
{
  vec3 q = p + uLook.z;
  vec3 bend = texture(uVolume, q * 0.19).rgb - 0.5;
  q += 0.95 * bend;
  float n = 0.56 * texture(uVolume, q * 0.43).r + 0.28 * texture(uVolume, q * 1.19 + 0.37).g;
  if (!fine) return (n - 0.42) * 1.19;
  vec3 small = texture(uVolume, q * 3.3 + 0.11).rgb;
  // Creases of the mid-size noise make thin filaments.
  float crease = 1.0 - abs(2.0 * small.g - 1.0);
  n += 0.12 * small.b + 0.05 * texture(uVolume, q * 8.9 + 0.53).r + 0.07 * (crease - 0.6);
  return n - 0.5;
}
// Gas density at `p`: a ragged cloud with dense cold clumps and a hollow that the stars have blown clear.
float density(vec3 p, bool fine)
{
  float shape = clouds(p, fine);
  float r = length(p * vec3(1.0, 1.18, 1.08));
  float body = 1.0 - smoothstep(0.30, 1.0, r);
  float hollow = smoothstep(0.07, 0.40, length((p - uStar.xyz) * vec3(1.0, 0.8, 1.0)) + 0.25 * shape);
  // The cloud thins out toward the edge of the marched sphere, so no wisp ends at a hard border.
  // Slow noise moves that edge in and out, so the outline is ragged, not round.
  float lumpy = r * (1.0 + 0.9 * (texture(uVolume, (p + uLook.z) * 0.27 + 0.19).g - 0.5));
  float d = shape * 5.2 + body * 1.5 - 0.95 - 2.4 * smoothstep(0.50, 0.95, lumpy) - 3.0 * smoothstep(0.80, 1.0, r);
  // Clumps: where the largest noise is high the gas is several times denser.
  float clump = smoothstep(0.52, 0.66, texture(uVolume, (p + uLook.z) * 0.33 + 0.71).b);
  return clamp(d, 0.0, 1.5) * (1.0 + 2.6 * clump) * hollow * (1.0 - smoothstep(0.95, 1.05, r));
}
void main()
{
  vec3 d = uTurn * normalize(uCamera * vec3(vNdc * uTan, 1.0));
  vec3 o = uEye;
  // March the part of the ray inside a sphere of radius 1.08.
  float b = dot(o, d), c = dot(o, o) - 1.08 * 1.08, h = b * b - c;
  if (h <= 0.0)
  {
    fragment = vec4(0.0);
    return;
  }
  float near = max(-b - sqrt(h), 0.0), far = -b + sqrt(h);
  if (far <= near)
  {
    fragment = vec4(0.0);
    return;
  }
  float steps = uLook.w, stride = (far - near) / steps;
  float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
  vec3 light = vec3(0.0);
  vec3 through = vec3(1.0);            // share of the light from behind, per colour
  for (float i = 0.0; i < steps; i += 1.0)
  {
    vec3 p = o + d * (near + (i + jitter) * stride);
    float gas = density(p, true);
    if (gas <= 0.001) continue;
    // Ultraviolet light from the star group, dimmed by the gas on the way.
    vec3 toStar = uStar.xyz - p;
    float range = length(toStar);
    float column = 0.0;
    for (float j = 0.5; j < 5.0; j += 1.0)
      column += density(p + toStar * (j / 5.0), false);
    column *= range / 5.0;
    float ultraviolet = uStar.w / (range * range + 0.02) * exp(-7.0 * column);
    float ionised = smoothstep(0.12, 0.9, ultraviolet);
    float hard = smoothstep(1.6, 7.0, ultraviolet);
    // Hydrogen glows where the gas is ionised, oxygen near the stars, and the fronts where the
    // ultraviolet light stops: the bright rims of the cold clumps.
    float squared = min(gas * gas, 2.5);
    float hydrogen = squared * ionised;
    float oxygen = squared * hard * 0.9;
    float front = squared * 4.0 * ionised * (1.0 - ionised) * 2.4;
    vec3 glow = uPalette * vec3(hydrogen, oxygen, front);
    // Dust reflects the blue part of the starlight.
    float visible = uStar.w / (range * range + 0.05) * exp(-3.0 * column);
    glow += uShine * (0.05 * gas * visible);
    // Dust blocks light; blue light more than red. Ionised gas holds little dust.
    vec3 block = exp(-uLook.y * gas * stride * vec3(0.75, 1.0, 1.35) * (1.0 - 0.8 * ionised));
    light += through * glow * (stride * uLook.x);
    through *= block;
    if (through.g < 0.01) break;
  }
  fragment = vec4(light, 1.0 - through.g);
}
