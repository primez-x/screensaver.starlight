// Both the direct disk and the thin lensed arcs sample the same parcels of gas.
uniform highp vec4 uInvStretch;
uniform highp float uPlungeEdge;

// A small residual emissivity crosses the last stable orbit and fades into the plunge.
// Keep the opaque outer disk separate from the much thinner inward flow.
highp float innerLight(highp float r)
{
  return smoothstep(uPlungeEdge, uDisk.x + .5, r) * (1.0 - smoothstep(uDisk.x, uDisk.x + 1.0, r));
}

// Schwarzschild free plunge with the energy and angular momentum of the last stable orbit.
// The radial Doppler term changes sign on the return leg of a deflected ray.
highp float plungeShift(highp float u, highp float b, highp float momentum, highp float leg)
{
  highp float f = 1.0 - 2.0 * u;
  highp float fall = max(6.0 * u - 1.0, 0.0);
  highp float radial = fall * sqrt(fall) / 3.0;
  highp float ray = sqrt(max(1.0 - f * b * b * u * u, 0.0));
  return (0.94280904 - sign(leg) * radial * ray) / f + 3.46410162 * momentum * u * u;
}

mediump float filaments(highp float az, highp float r, highp float v, highp float turn, highp float lod)
{
  highp float depth = max(uDisk.x - r, 0.0);
  if (depth > 0.0)
  {
    turn = 3.67423461 * (1.0 - 2.0 / r) / (r * r);
    az += .12 * depth;
  }
  mediump float a = textureLod(uNoise, vec2(az + turn * uFlow0.x + uFlow0.y, abs(v)), lod).r;
  mediump float b = textureLod(uNoise, vec2(az + turn * uFlow1.x + uFlow1.y, abs(v)), lod).r;
  mediump float n = 1.0 + (uDisk.z * (a * a * uFlow0.z + b * b * uFlow1.z) - 1.0) * uFlow0.w;
  mediump float heat = 0.0;
  for (int i = 0; i < uSpots; ++i)
  {
    highp float dr = r - uSpot[i].y;
    highp float d2 = dr * dr * uSpot[i].w;
    if (d2 >= 12.0) continue;
    // Stretch a music pulse along the spiral. A captured body starts as a round spot.
    highp float inv = uInvStretch[i];
    highp float trail = (1.0 - inv) * dr * .024;
    highp float arc = (fract(az - uSpot[i].x - trail + .5) - .5) * 6.2831853 * uSpot[i].y * inv;
    d2 += arc * arc * uSpot[i].w;
    if (d2 < 12.0)
    {
      mediump float gain = uSpot[i].z * exp2(-d2 * LOG2E);
      if (inv < 1.0) heat += gain;
      else n += gain;
    }
  }
  // Preserve fine dark lanes under a flare and compress overlapping peaks before bloom.
  return max(n, 0.0) + (.18 + clamp(n, 0.0, 1.5)) * (heat / (1.0 + .16 * heat));
}
