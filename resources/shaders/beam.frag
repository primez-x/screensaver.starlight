#version 300 es
precision mediump float;
// One jet burst along the axis of the disk, seen from any place. Drawn inside a tight oriented
// screen-space ribbon quad (2 triangles) instead of a huge axis-aligned scissor box.
uniform highp mat3 uCamera;
uniform highp vec2 uTan;
uniform highp vec3 uHolePlace;         // hole centre from the camera, in hole masses
uniform highp vec3 uAxis;              // disk axis (unit)
uniform vec3 uTint;
uniform highp vec4 uBurst;             // strength, distance of the burst front, half to draw (1 near, -1 far, 0 both), fade
in highp vec2 vNdc;
out vec4 fragment;
const float LOG2E = 1.44269504;
void main()
{
  highp vec3 d = normalize(uCamera * vec3(vNdc * uTan, 1.0));
  highp float along_ray = dot(d, uAxis);
  highp float sine2 = max(1.0 - along_ray * along_ray, 1e-4);
  highp float toHole = dot(d, uHolePlace), axisToHole = dot(uAxis, uHolePlace);
  highp float invSine2 = 1.0 / sine2;
  highp float t = (toHole - along_ray * axisToHole) * invSine2;
  highp float s = (along_ray * toHole - axisToHole) * invSine2;
  highp vec3 gap = d * t - (uHolePlace + uAxis * s);
  highp float along = abs(s);
  highp float width = 0.32 + 0.03 * along;
  float g2 = float(min(dot(gap, gap) / (2.0 * width * width), 40.0));
  float beam = exp2(-g2 * LOG2E) / (max(sqrt(float(sine2)), 0.12) * float(1.0 + 0.06 * along));
  float reach = (1.0 - smoothstep(float(uBurst.y - 6.0), float(uBurst.y + 1.0), float(along)))
                * smoothstep(6.5, 12.0, float(along)) * exp2(-float(min(along * (LOG2E / 34.0), 58.0)));
  // A narrow hot spine and outward shocks sit inside the cooler, expanding sheath.
  float phase = float(along - uBurst.y);
  float c = 0.5 + 0.5 * cos(phase * .82 + .65 * sin(phase * .39));
  float knots = c * c * c;
  float spine = exp2(-g2 * (LOG2E * 11.0));
  vec3 plasma = uTint * (.45 + .55 * knots)
              + mix(uTint, vec3(1.0), .72) * spine * (.38 + 1.62 * knots);
  float nearSide = sign(float(s)) * sign(float(-axisToHole));
  float toward = 0.775 + 0.225 * nearSide;
  float half_ok = uBurst.z == 0.0 || nearSide * float(uBurst.z) > 0.0 ? 1.0 : 0.0;
  float seen = step(0.0, float(t)) * half_ok;
  fragment = vec4(plasma * (float(uBurst.x * uBurst.w) * 0.8 * beam * reach * toward * seen), 0.0);
}
