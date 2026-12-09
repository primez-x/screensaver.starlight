#version 300 es
precision highp float;
// The Milky Way as a thin glowing slab, seen from inside or from far outside. Lengths are kiloparsecs
// in galactic axes with the Sun at the origin: x toward the galactic centre, y toward longitude 90, z north.
// The map is a top view of the disk.
uniform sampler2D uMap;              // top view of the galaxy, display values, with smaller levels
uniform mat3 uCamera;
uniform vec2 uTan;
uniform mat3 uGalactic;              // sky direction to galactic direction
uniform vec3 uEye;                   // camera position
uniform vec4 uMapPlace;              // map coordinate of the Sun (u, v from the top), 1 / map width in kiloparsecs, map texels per kiloparsec
uniform vec4 uLook;                  // light gain, dust strength, star layer height, march steps of a flat ray
uniform vec2 uDetail;                // height levels of a steep ray, view angle of one pixel of the target
in vec2 vNdc;
out vec4 fragment;
// Height of the star layer over the map place `xy`: thicker round the centre, where the bar and the bulge stand.
float layerHeight(vec2 xy)
{
  vec2 fromCentre = xy - vec2(8.0, 0.0);
  return uLook.z * (1.0 + 3.2 * exp(-dot(fromCentre, fromCentre) / 7.0));
}
// Face-on light of the disk at the map place `xy` (linear rgb); zero outside the map. `span` is the length on the
// map that the sample stands for, in kiloparsecs: the size of one pixel there, or half of the way to the next
// sample of the ray where that is longer. The map level follows that length, so a ray with few samples does not
// catch or miss the small bright places of the map. The loops give no screen derivatives.
vec3 mapLight(vec2 xy, float span)
{
  vec2 uv = vec2(uMapPlace.x - xy.y * uMapPlace.z, uMapPlace.y - xy.x * uMapPlace.z);
  if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return vec3(0.0);
  vec3 shown = textureLod(uMap, uv, log2(max(span * uMapPlace.w, 1.0))).rgb;
  return mix(shown / 12.92, pow((shown + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), shown));
}
// Dust against stars at height `z`: the dust lies in a layer of 70 parsecs, densest where the arms shine.
float dustShare(vec3 colour, float z, float height)
{
  float stars = 1.0 / cosh(z / height);
  return exp(-z * z / 0.0098) / 0.175 * (0.25 + 2.2 * max(colour.b, colour.g)) / max(stars * stars / (2.0 * height), 1e-4);
}
void main()
{
  vec3 d = uGalactic * normalize(uCamera * vec3(vNdc * uTan, 1.0));
  vec3 o = uEye;
  float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
  vec3 light = vec3(0.0);
  vec3 through = vec3(1.0);
  float steep = abs(d.z);
  // Steep rays use height levels, flat rays a march by distance; between, both blend.
  float byLevel = smoothstep(0.10, 0.24, steep);
  vec3 lightA = vec3(0.0), throughA = vec3(1.0);
  if (byLevel > 0.0)
  {
    // The ray crosses the layer: sample levels that each hold the same share of the layer's light, nearest first.
    vec2 base = o.xy + d.xy * (-o.z / d.z);
    float height = layerHeight(base);
    float slant = 1.0 / steep;
    for (float k = 0.0; k < uDetail.x; k += 1.0)
    {
      float share = (k + jitter) / uDetail.x;
      float z = height * atanh(clamp((d.z > 0.0 ? share : 1.0 - share) * 2.0 - 1.0, -0.9995, 0.9995));
      float t = (z - o.z) / d.z;
      if (t <= 0.0) continue;
      // Along the ray the levels lie apart by the step of the height, seen at the slant of the ray.
      float inside = 1.0 - (2.0 * share - 1.0) * (2.0 * share - 1.0);
      float apart = 2.0 * height / (uDetail.x * max(inside, 0.002)) * length(d.xy) * slant;
      vec3 colour = mapLight(o.xy + d.xy * t, max(t * uDetail.y, 0.5 * apart));
      float piece = slant / uDetail.x;
      lightA += throughA * colour * (piece * uLook.x);
      throughA *= exp(-uLook.y * dustShare(colour, z, height) * piece * vec3(0.7, 1.0, 1.4) * 0.07);
    }
  }
  if (byLevel < 1.0)
  {
    // The ray runs along the layer: march by distance.
    float reach = 1.6;
    float t0 = steep > 1e-5 ? (-reach - o.z) / d.z : -1e9, t1 = steep > 1e-5 ? (reach - o.z) / d.z : 1e9;
    float near = max(min(t0, t1), 0.0), far = min(max(t0, t1), near + 70.0);
    if (abs(o.z) > reach && steep <= 1e-5) far = near;
    float stride = (far - near) / uLook.w;
    for (float i = 0.0; i < uLook.w; i += 1.0)
    {
      float t = near + (i + jitter) * stride;
      vec3 p = o + d * t;
      float height = layerHeight(p.xy);
      vec3 colour = mapLight(p.xy, max(t * uDetail.y, 0.5 * stride * length(d.xy)));
      float layer = 1.0 / cosh(p.z / height);
      float stars = layer * layer / (2.0 * height);
      light += through * colour * (stars * stride * uLook.x);
      through *= exp(-uLook.y * dustShare(colour, p.z, height) * stars * stride * vec3(0.7, 1.0, 1.4) * 0.07);
    }
  }
  light = mix(light, lightA, byLevel);
  through = mix(through, throughA, byLevel);
  fragment = vec4(light, 1.0 - through.g);
}
