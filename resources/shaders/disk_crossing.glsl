void evalLean(highp float swept, highp float az, highp vec2 du, out highp float lit, out mediump float clr)
{
  lit = 0.0;
  clr = 1.0;
  highp float phi = vPh.x - abs(vPh.y + swept);
  highp float eta = clamp(phi * vPh.w, 0.0, 1.0);
  highp float u = (vKin.y > 0.0 && vPh.z > 0.0 && phi > 0.0)
    ? textureLod(uGeo, vec2(vPh.z, eta * (255.0 / 256.0) + (0.5 / 256.0)), 0.0).r
    : 0.0;
  highp float r = 1.0 / clamp(u, uDiskInv.x, uDiskInv.y);
  highp float v = (r - uDisk.x) * uDiskInv.z;
  highp vec2 dv = vec2(dFdx(v), dFdy(v)) * 512.0;
  if (u <= uDiskInv.x || u >= uDiskInv.y) return;
  highp float lod = 0.5 * log2(max(max(du.x * du.x + dv.x * dv.x, du.y * du.y + dv.y * dv.y), 1.0));
  mediump float um = float(u), rm = float(r);
  mediump float sqrtU = sqrt(um);
  mediump float turn = um * sqrtU;
  mediump float uScaled = um * 15.608074;
  mediump float e0 = clamp((rm - float(uDisk.x)) * 1.25, 0.0, 1.0);
  mediump float e1 = clamp((float(uDisk.y) - rm) * (1.0 / 6.5), 0.0, 1.0);
  mediump float edge = (e0 * e0 * (3.0 - 2.0 * e0)) * (e1 * e1 * (3.0 - 2.0 * e1));
  mediump float light = ((1.0 - float(uDiskInv.w) * sqrtU) * (uScaled * uScaled * uScaled)) * edge;
  mediump float inner = innerLight(r);
  light += .32 * inner;
  edge = max(edge, .52 * inner);
  highp float shift = (r < uDisk.x ? plungeShift(u, vKin.z, vKin.x, vPh.y + swept)
                                   : (1.0 + turn * vKin.x) * inversesqrt(1.0 - 3.0 * u)) * vKin.y;
  shift = max(shift, 1e-3);
  highp float lev = min(float(light) / (shift * shift * shift), 60000.0);
  mediump float sL = clamp(light * (1.0 / 1.2), 0.0, 1.0);
  clr = 1.0 - clamp(edge * (0.55 + 0.4 * (sL * sL * (3.0 - 2.0 * sL))), 0.0, 0.96);
  mediump float n = filaments(az, r, v, turn, lod);
  lit = lev * (n * uDisk.w * uLevel.x);
}
