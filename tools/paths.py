#!/usr/bin/env python3
"""Light paths round the hole for a camera at any radius, hovering or falling.

This file is the reference for src/Paths.cpp: tools/golden_paths.py writes test values from these functions.

Lengths are hole masses. The paths are computed in the frame that falls freely from rest at infinity
(the "rain" frame), which is regular at the horizon. A camera state is (radius, beta, w, gamma):
beta = sqrt(2 / radius) is the speed of the rain frame past a hovering observer, and w is the radial
speed of the camera relative to the rain frame (outward positive). A hovering camera has w = beta;
a camera in free fall from rest at infinity has w = 0. Inside the horizon no camera can hover.
"""
import math
import numpy as np

PI = math.pi
BC = 3 * math.sqrt(3)


def camera_state(radius, fall=None):
    """`fall` is w, the radial speed relative to free fall; None means a hovering camera (outside the horizon only)."""
    beta = math.sqrt(2 / radius)
    w = beta if fall is None else fall
    if not abs(w) < 1:
        raise ValueError('no camera can hover at radius %.3f' % radius)
    return radius, beta, w, 1 / math.sqrt(1 - w * w)


def falling(radius, share):
    """A camera that lets go of a hover: the proper radial speed is `share` (0 to 1) of sqrt(2 / radius), the speed of free fall."""
    if not (radius > 0 and 0 <= share <= 1):
        raise ValueError('no camera can fall with that share of the free-fall speed')
    # In the rain frame the proper radial speed of the camera is gamma (w - beta). That speed is -share beta.
    beta = math.sqrt(2 / radius)
    fall = share * beta
    root = 1 - beta * beta + fall * fall
    if root < 0:
        raise ValueError('no camera can fall that slowly at radius %.3f' % radius)
    return camera_state(radius, (beta - fall * math.sqrt(root)) / (1 + fall * fall))


def rays(alpha, state):
    """Light that arrives from look directions at angle `alpha` from the hole direction (camera frame).

    Returns the impact parameter, the start slope du/dphi of the path traced back from the camera,
    the energy gain (camera energy / energy at infinity) and whether light from outside can arrive.
    """
    radius, beta, w, gamma = state
    out_cam = -np.cos(alpha)                       # outward radial part of the look direction
    out = (out_cam - w) / (1 - w * out_cam)        # the same part in the rain frame (aberration)
    side = np.sin(alpha) / (gamma * (1 - w * out_cam))         # sideways part; from the sine, so small angles keep precision
    energy = 1 + beta * out                        # energy at infinity / energy in the rain frame
    ok = energy > 1e-9
    safe = np.where(ok, energy, 1.0)
    with np.errstate(divide='ignore', over='ignore'):
        slope = -(out + beta) / (radius * np.maximum(side, 1e-300))
    return radius * side / safe, slope, gamma * (1 + w * out) / safe, ok


def shadow_angle(state):
    """Angular radius of the shadow in the camera frame: the look direction of the critical light path."""
    radius, beta, w, gamma = state
    # Impact parameter minus the critical value, times the positive energy factor; angle from the outward direction.
    f = lambda angle: radius * math.sin(angle) - BC * (1 + beta * math.cos(angle))
    if beta < 1:
        tangent = math.acos(-beta)                 # look direction whose path touches a circle round the hole
        low, high = (tangent, PI) if radius > 3 else (0.0, tangent)
    else:
        low, high = 0.0, math.acos(-1 / beta)
    rising = f(high) > f(low)
    for _ in range(200):
        middle = .5 * (low + high)
        if (f(middle) > 0) == rising:
            high = middle
        else:
            low = middle
    critical = .5 * (low + high)
    cam = (math.cos(critical) + w) / (1 + w * math.cos(critical))
    return PI - math.acos(max(-1.0, min(1.0, cam)))


def rk4(u, v, h):
    """One step of u'' = 3 u^2 - u (u = 1 / radius, by swept angle)."""
    f = lambda x: 3 * x * x - x
    k1u, k1v = v, f(u)
    k2u, k2v = v + .5 * h * k1v, f(u + .5 * h * k1u)
    k3u, k3v = v + .5 * h * k2v, f(u + .5 * h * k2u)
    k4u, k4v = v + h * k3v, f(u + h * k3u)
    return u + h / 6 * (k1u + 2 * k2u + 2 * k3u + k4u), v + h / 6 * (k1v + 2 * k2v + 2 * k3v + k4v)


def step_for(radius, h):
    """A smaller step deep in the hole, where the path equation is stiff."""
    return min(h, .04 / math.sqrt(3 / radius + 1))


def carlson_rf(x, y, z):
    """Symmetric elliptic integral of the first kind R_F(x, y, z) to double precision."""
    for _ in range(24):
        sx, sy, sz = math.sqrt(x), math.sqrt(y), math.sqrt(z)
        lam = sx * sy + sy * sz + sz * sx
        x, y, z = 0.25 * (x + lam), 0.25 * (y + lam), 0.25 * (z + lam)
        ave = (x + y + z) / 3.0
        dx, dy, dz = (ave - x) / ave, (ave - y) / ave, (ave - z) / ave
        if max(abs(dx), abs(dy), abs(dz)) < 1e-4:
            e2 = dx * dy - dz * dz
            e3 = dx * dy * dz
            return (1.0 - e2 / 10.0 + e3 / 14.0 + e2 * e2 / 24.0 - 3.0 * e2 * e3 / 44.0) / math.sqrt(ave)
    return 1.0 / math.sqrt((x + y + z) / 3.0)


def _scatter_roots(b):
    """Three real roots u1 < 0 < u2 < 1/3 < u3 < 1/2 of 2 u^3 - u^2 + 1/b^2 = 0 for b > BC."""
    c = 1.0 / (b * b)
    if c < 1e-4:
        u2 = 1.0 / b + 1.0 / (b * b)
        for _ in range(4):
            u2 -= (2.0 * u2**3 - u2**2 + c) / (6.0 * u2**2 - 2.0 * u2)
    else:
        psi = math.acos(max(-1.0, min(1.0, 1.0 - 54.0 * c))) / 3.0
        u2 = 1.0 / 6.0 - math.cos(psi + PI / 3.0) / 3.0
        for _ in range(2):
            df = 6.0 * u2**2 - 2.0 * u2
            if abs(df) > 1e-15:
                u2 -= (2.0 * u2**3 - u2**2 + c) / df
    q = 0.5 - u2
    u3 = 0.5 * (q + math.sqrt(max(0.0, q * (q + 4.0 * u2))))
    return -(u2 * q) / u3, u2, u3


def _phi_scatter_turn(u1, u2, u3, u):
    """Integral from u to u2 of dt / sqrt(2 t^3 - t^2 + 1/b^2) for 0 <= u <= u2."""
    if u >= u2:
        return 0.0
    return math.sqrt(2.0 * (u2 - u)) * carlson_rf((u3 - u2) * (u2 - u1), (u3 - u) * (u2 - u1), (u - u1) * (u3 - u2))


def _phi_plunge(b, u):
    """Integral from 0 to u of dt / sqrt(2 t^3 - t^2 + 1/b^2) for 0 < b < BC."""
    if u <= 0.0:
        return 0.0
    if b < 1e-9:
        return b * u
    c = 1.0 / (b * b)
    psi = math.acosh(max(1.0, 54.0 * c - 1.0)) / 3.0
    u1 = 1.0 / 6.0 - math.cosh(psi) / 3.0
    for _ in range(3):
        u1 -= (2.0 * u1**3 - u1**2 + c) / (6.0 * u1**2 - 2.0 * u1)
    p = 0.25 - 0.5 * u1
    q2 = (6.0 * u1 + 1.0) * (2.0 * u1 - 1.0) / 16.0
    H = math.sqrt(u1 * (3.0 * u1 - 1.0))
    one_minus_m = q2 / (2.0 * H * (H + p - u1))

    def ellip_f(s):
        sin_a = 2.0 * math.sqrt(H * s) / (H + s)
        cos_a = (H - s) / (H + s)
        cos2 = cos_a * cos_a
        acute = sin_a * carlson_rf(cos2, cos2 + one_minus_m * sin_a * sin_a, 1.0)
        return acute if s <= H else 2.0 * carlson_rf(0.0, one_minus_m, 1.0) - acute

    return (ellip_f(u - u1) - ellip_f(-u1)) / math.sqrt(2.0 * H)


def bend_table(state, count=1024, first=1e-6, h=.004, turns=4.0):
    """Sky angle (from the hole direction) seen at image angle alpha, for alpha log-spaced from the shadow edge to pi."""
    radius = state[0]
    u_cam = 1.0 / radius
    shadow = shadow_angle(state)
    alpha = shadow + np.exp(math.log(first) + np.linspace(0, 1, count) * (math.log(PI - shadow) - math.log(first)))
    alpha[-1] = PI
    b_arr, v_arr, gain, ok_arr = rays(alpha, state)
    limit = PI + turns * PI
    escape = np.full(count, limit)
    for i in range(count):
        if not ok_arr[i]:
            continue
        b, v = float(b_arr[i]), float(v_arr[i])
        if b <= BC:
            if v < 0.0:
                escape[i] = 0.0 if b < 1e-9 else min(_phi_plunge(b, u_cam), limit)
        elif u_cam < 1.0 / 3.0:
            u1, u2, u3 = _scatter_roots(b)
            turn = _phi_scatter_turn(u1, u2, u3, 0.0)
            to_turn = _phi_scatter_turn(u1, u2, u3, u_cam)
            escape[i] = min(turn - to_turn if v < 0.0 else turn + to_turn, limit)
    return alpha, PI - escape, gain, shadow, first


def image_table(alpha, beta, gain, count=2048, cap=60.0):
    """Star images by source angle. Row 0: (angle, light gain) of the primary and of the secondary image; row 1: their energy gains."""
    keep = np.concatenate([[True], np.diff(beta) > 1e-9]) & (beta > beta.min() + 1e-6)
    alpha, beta, gain = alpha[keep], beta[keep], gain[keep]
    source = PI * np.linspace(0, 1, count) ** 2
    slope = np.gradient(alpha, beta)
    lut = np.zeros((2, count, 4), np.float32)
    for column, target in ((0, source), (2, -source)):
        image = np.interp(target, beta, alpha)
        energy = np.interp(target, beta, gain)
        area = np.abs(np.sin(image) / np.maximum(np.sin(source), 1e-6) * np.interp(target, beta, slope))
        lut[0, :, column], lut[0, :, column + 1] = image, np.minimum(area * energy ** 4, cap)
        lut[1, :, column // 2] = energy
    lut[0, 0, 1] = lut[0, 0, 3] = cap
    return lut


def widest_angle(state, reach):
    """Largest look angle at which a path can still come within `reach` of the hole; pi for a camera inside that radius."""
    radius, beta, w, _ = state
    if radius <= reach + 1:
        return PI
    shadow = shadow_angle(state)
    if float(rays(np.array([PI / 2]), state)[0][0]) <= reach:
        return PI
    tangent = math.acos(max(-1.0, min(1.0, (beta - w) / (1.0 - beta * w))))
    low, high = shadow, min(PI / 2, tangent)
    for _ in range(64):
        mid = 0.5 * (low + high)
        if float(rays(np.array([mid]), state)[0][0]) < reach:
            low = mid
        else:
            high = mid
    return 0.5 * (low + high)


def orbit_table(state, rows=1024, cols=1024, span=3.05 * PI, sub=2, reach=40.0):
    """1 / radius along the paths traced back from the camera, by look angle and swept angle.

    Rows use cubic spacing round the shadow edge, out to the widest angle that can meet the disk.
    An escaped path reads 0; a path that cannot come from outside reads 2.
    """
    radius = state[0]
    shadow = shadow_angle(state)
    widest = widest_angle(state, reach)
    s = 2 * np.linspace(0, 1, rows) - 1
    alpha = np.clip(shadow + s ** 3 * np.where(s < 0, shadow, widest - shadow), 0.0, PI)
    b, v, gain, ok = rays(alpha, state)
    u = np.full(rows, 1 / radius)
    table = np.zeros((rows, cols), np.float32)
    flying = np.where(ok, 0, 1)                    # 0 flying, 1 lost, 2 escaped
    table[:, 0] = np.where(ok, np.minimum(u, 1.5), 2.0)
    column = span / (cols - 1)
    sub = max(sub, int(math.ceil(column / step_for(radius, column / sub))))
    h = column / sub
    with np.errstate(over='ignore', invalid='ignore'):
        for col in range(1, cols):
            for _ in range(sub):
                nu, nv = rk4(u, v, h)
                live = flying == 0
                u, v = np.where(live, nu, u), np.where(live, nv, v)
                # Inward inside the photon sphere, or a value that is no number: no way out.
                flying = np.where(live & (~np.isfinite(u) | ~np.isfinite(v) | ((v > 0) & ~(u < 1 / 3))), 1, np.where(live & (u <= 0), 2, flying))
            table[:, col] = np.where(flying == 1, 2.0, np.where(flying == 2, 0.0, np.minimum(u, 1.5)))
    return table, shadow, widest, span
