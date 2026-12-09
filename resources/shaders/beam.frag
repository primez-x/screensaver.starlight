#version 300 es
precision highp float;
// One jet burst along the axis of the disk, seen from any place. The beam is a thin column of light;
// each pixel takes the light along the view ray through that column.
uniform mat3 uCamera;
uniform vec2 uTan;
uniform vec3 uHolePlace;             // hole centre from the camera, in hole masses
uniform vec3 uAxis;                  // disk axis (unit)
uniform vec3 uTint;
uniform vec4 uBurst;                 // strength, distance of the burst front, half to draw (1 near the camera, -1 far, 0 both), fade
in vec2 vNdc;
out vec4 fragment;
void main()
{
  vec3 d = normalize(uCamera * vec3(vNdc * uTan, 1.0));
  // Closest approach of the view ray to the axis line through the hole.
  float along_ray = dot(d, uAxis);
  float sine2 = max(1.0 - along_ray * along_ray, 1e-4);
  float toHole = dot(d, uHolePlace), axisToHole = dot(uAxis, uHolePlace);
  float t = (toHole - along_ray * axisToHole) / sine2;       // distance along the view ray
  float s = (along_ray * toHole - axisToHole) / sine2;       // place along the axis, from the hole
  vec3 gap = d * t - (uHolePlace + uAxis * s);
  float along = abs(s);
  float width = 0.32 + 0.03 * along;
  // Column of a Gaussian beam: a ray that runs along the beam collects more light.
  float beam = exp(-dot(gap, gap) / (2.0 * width * width)) / (max(sqrt(sine2), 0.12) * (1.0 + 0.06 * along));
  // Nothing ahead of the front, and nothing next to the hole, where the light paths bend.
  float reach = smoothstep(uBurst.y + 1.0, uBurst.y - 6.0, along) * smoothstep(7.0, 17.0, along) * exp(-along / 34.0);
  float knots = 0.55 + 0.45 * pow(0.5 + 0.5 * cos((along - uBurst.y) * 0.55), 3.0);
  // The jet on the camera's side of the disk points toward the camera and is brighter.
  float nearSide = sign(s) * sign(-axisToHole);
  float toward = 0.775 + 0.225 * nearSide;
  float half_ok = uBurst.z == 0.0 || nearSide * uBurst.z > 0.0 ? 1.0 : 0.0;
  float seen = step(0.0, t) * half_ok;
  fragment = vec4(uTint * (uBurst.x * uBurst.w * 0.8 * beam * reach * knots * toward * seen), 0.0);
}
