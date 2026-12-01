import math
from pathlib import Path

from measure_cyclist_pack import load_skeleton, load_clip, quat_to_mat, sample_keyed

PACK = Path("/mnt/d/plugins/DrivablesNVSE/mod/meshes/characters/_male/idleanims/drivables/cyclist_pack")

#bike model space, x forward y left z up, RotControl at origin (from bicycle_onebody.nif)
GRIP_L = [24.75, 14.35, 90.64]
GRIP_R = [24.75, -14.35, 90.64]
PEDAL_L = [1.69, 7.00, 11.41]
PEDAL_R = [-16.76, -7.00, 30.57]
#seat: fRiderFwdOffset -26, fRiderZOffset -8, fBicycleAnimZ 14
SEAT = [-26.0, 0.0, 6.0]
#skeleton faces -Y in clip space, bike forward is +X: rotate +90 about z
SEAT_ROT = [[0.0, -1.0, 0.0], [1.0, 0.0, 0.0], [0.0, 0.0, 1.0]]


def mat_mul(a, b):
    return [[sum(a[r][k] * b[k][c] for k in range(3)) for c in range(3)] for r in range(3)]


def mat_t(m):
    return [[m[c][r] for c in range(3)] for r in range(3)]


def mat_vec(m, v):
    return [sum(m[r][k] * v[k] for k in range(3)) for r in range(3)]


def v_sub(a, b):
    return [a[i] - b[i] for i in range(3)]


def v_add_scaled(a, b, s):
    return [a[i] + b[i] * s for i in range(3)]


def v_dot(a, b):
    return sum(a[i] * b[i] for i in range(3))


def v_cross(a, b):
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def v_len(a):
    return math.sqrt(v_dot(a, a))


def v_norm(a):
    l = v_len(a)
    if l < 1e-4:
        return None
    return [a[i] / l for i in range(3)]


class Node:
    def __init__(self, name, parent, local_t, local_r):
        self.name = name
        self.parent = parent
        self.children = []
        self.local_t = list(local_t)
        self.local_r = [row[:] for row in local_r]
        self.world_t = [0, 0, 0]
        self.world_r = [[1, 0, 0], [0, 1, 0], [0, 0, 1]]
        if parent:
            parent.children.append(self)

    def update(self):
        if self.parent is None:
            self.world_r = [row[:] for row in self.local_r]
            self.world_t = list(self.local_t)
        else:
            self.world_r = mat_mul(self.parent.world_r, self.local_r)
            self.world_t = [self.parent.world_t[i]
                            + sum(self.parent.world_r[i][k] * self.local_t[k] for k in range(3))
                            for i in range(3)]
        for c in self.children:
            c.update()


def build_scene(nodes, order, tracks, t):
    scene = {}
    root = None
    for name in order:
        info = nodes[name]
        local_r = info["rot"]
        local_t = info["trans"]
        if name in tracks:
            rot_keys, trans_keys, const_rot, const_trans = tracks[name]
            rk = sample_keyed(rot_keys, t, 4)
            if rk is not None:
                local_r = quat_to_mat(*rk)
            elif not any(math.isnan(v) for v in const_rot):
                local_r = quat_to_mat(*const_rot)
            tk = sample_keyed(trans_keys, t, 3)
            if tk is not None:
                local_t = list(tk)
            elif not any(math.isnan(v) for v in const_trans):
                local_t = list(const_trans)
        parent = scene.get(info["parent"])
        node = Node(name, parent, local_t, local_r)
        scene[name] = node
        if parent is None and root is None:
            root = node
    #seat the rig in bike space
    root.local_r = mat_mul(SEAT_ROT, root.local_r)
    root.local_t = [SEAT[i] + sum(SEAT_ROT[i][k] * root.local_t[k] for k in range(3)) for i in range(3)]
    root.update()
    return scene, root


def rotation_between(f, t):
    f = v_norm(f)
    t = v_norm(t)
    if f is None or t is None:
        return None
    c = max(-1.0, min(1.0, v_dot(f, t)))
    axis = v_cross(f, t)
    s = v_len(axis)
    if s < 1e-5:
        if c > 0:
            return [[1, 0, 0], [0, 1, 0], [0, 0, 1]]
        ref = [1, 0, 0] if abs(f[0]) < 0.8 else [0, 1, 0]
        axis = v_norm(v_cross(f, ref))
        if axis is None:
            return None
        s = 0.0
    else:
        axis = [axis[i] / s for i in range(3)]
    oc = 1.0 - c
    x, y, z = axis
    return [
        [c + x * x * oc, x * y * oc - z * s, x * z * oc + y * s],
        [y * x * oc + z * s, c + y * y * oc, y * z * oc - x * s],
        [z * x * oc - y * s, z * y * oc + x * s, c + z * z * oc],
    ]


DEGENERATE = []


def aim(node, child_world, target_world):
    f = v_sub(child_world, node.world_t)
    t = v_sub(target_world, node.world_t)
    nf, nt = v_norm(f), v_norm(t)
    if nf and nt and v_dot(nf, nt) < -0.5:
        DEGENERATE.append((node.name, v_dot(nf, nt)))
    delta = rotation_between(f, t)
    if delta is None:
        return False
    world = mat_mul(delta, node.world_r)
    node.local_r = mat_mul(mat_t(node.parent.world_r), world)
    node.update()
    return True


def solve_arm(upper, fore, hand, target, forward, up, outward):
    shoulder = upper.world_t
    elbow = fore.world_t
    wrist = hand.world_t
    ul = v_len(v_sub(elbow, shoulder))
    ll = v_len(v_sub(wrist, elbow))
    direction = v_sub(target, shoulder)
    td = v_len(direction)
    direction = v_norm(direction)
    if direction is None or ul < 0.1 or ll < 0.1:
        return 999.0
    sd = max(min(td, ul + ll - 0.05), abs(ul - ll) + 0.05)
    along = (ul * ul - ll * ll + sd * sd) / (2.0 * sd)
    h2 = ul * ul - along * along
    h = math.sqrt(h2) if h2 > 0 else 0.0
    pole = v_add_scaled(shoulder, forward, -8.0)
    pole = v_add_scaled(pole, outward, 26.0)
    pole = v_add_scaled(pole, up, -8.0)
    pd = v_sub(pole, shoulder)
    pd = v_add_scaled(pd, direction, -v_dot(pd, direction))
    pd = v_norm(pd) or outward
    et = v_add_scaled(shoulder, direction, along)
    et = v_add_scaled(et, pd, h)
    aim(upper, elbow, et)
    aim(fore, hand.world_t, target)
    return v_len(v_sub(hand.world_t, target))


def solve_leg(thigh, calf, foot, toe, target, forward, up, outward):
    hip = thigh.world_t
    knee = calf.world_t
    ankle = foot.world_t
    ul = v_len(v_sub(knee, hip))
    ll = v_len(v_sub(ankle, knee))
    direction = v_sub(target, hip)
    td = v_len(direction)
    direction = v_norm(direction)
    if direction is None or ul < 0.1 or ll < 0.1:
        return 999.0
    sd = max(min(td, ul + ll - 0.05), abs(ul - ll) + 0.05)
    along = (ul * ul - ll * ll + sd * sd) / (2.0 * sd)
    h2 = ul * ul - along * along
    h = math.sqrt(h2) if h2 > 0 else 0.0
    pole = v_add_scaled(hip, forward, 26.0)
    pole = v_add_scaled(pole, outward, 5.0)
    pole = v_add_scaled(pole, up, -4.0)
    pd = v_sub(pole, hip)
    pd = v_add_scaled(pd, direction, -v_dot(pd, direction))
    pd = v_norm(pd) or forward
    kt = v_add_scaled(hip, direction, along)
    kt = v_add_scaled(kt, pd, h)
    aim(thigh, knee, kt)
    aim(calf, foot.world_t, target)
    fw = foot.world_t
    td2 = v_sub(toe.world_t, fw)
    tl = v_len(td2)
    flat = v_add_scaled(td2, up, -v_dot(td2, up))
    flat = v_norm(flat)
    if flat and tl > 0.1:
        aim(foot, toe.world_t, v_add_scaled(fw, flat, tl))
    return v_len(v_sub(foot.world_t, target))


def grip_pose(s):
    n = {k: s[v] for k, v in {
        "spine": "Bip01 Spine", "spine1": "Bip01 Spine1", "spine2": "Bip01 Spine2",
        "clavL": "Bip01 L Clavicle", "clavR": "Bip01 R Clavicle",
        "armL": "Bip01 L UpperArm", "armR": "Bip01 R UpperArm",
        "foreL": "Bip01 L Forearm", "foreR": "Bip01 R Forearm",
        "handL": "Bip01 L Hand", "handR": "Bip01 R Hand"}.items()}
    grip_mid = [(GRIP_L[i] + GRIP_R[i]) * 0.5 for i in range(3)]
    up = [0.0, 0.0, 1.0]
    side = v_sub(GRIP_L, GRIP_R)
    side = v_add_scaled(side, up, -v_dot(side, up))
    side = v_norm(side)
    spine_root = n["spine"].world_t
    forward = v_sub(grip_mid, spine_root)
    forward = v_add_scaled(forward, up, -v_dot(forward, up))
    forward = v_add_scaled(forward, side, -v_dot(forward, side))
    forward = v_norm(forward)
    scale = v_len(v_sub(n["spine1"].world_t, spine_root)) / 7.47
    scale = max(0.75, min(1.35, scale))
    s1t = v_add_scaled(v_add_scaled(spine_root, forward, 1.7 * scale), up, 7.3 * scale)
    s2t = v_add_scaled(v_add_scaled(spine_root, forward, 5.9 * scale), up, 15.3 * scale)
    ct = v_add_scaled(v_add_scaled(grip_mid, forward, -4.8 * scale), up, 30.6 * scale)
    aim(n["spine"], n["spine1"].world_t, s1t)
    aim(n["spine1"], n["spine2"].world_t, s2t)
    clav_mid = [(n["clavL"].world_t[i] + n["clavR"].world_t[i]) * 0.5 for i in range(3)]
    aim(n["spine2"], clav_mid, ct)
    sm = v_add_scaled(v_add_scaled(grip_mid, forward, -4.8 * scale), up, 23.6 * scale)
    aim(n["clavL"], n["armL"].world_t, v_add_scaled(sm, side, 11.0 * scale))
    aim(n["clavR"], n["armR"].world_t, v_add_scaled(sm, side, -11.0 * scale))
    rl = solve_arm(n["armL"], n["foreL"], n["handL"], GRIP_L, forward, up, side)
    rr = solve_arm(n["armR"], n["foreR"], n["handR"], GRIP_R, forward, up,
                   [-side[0], -side[1], -side[2]])
    return rl, rr


def pedal_pose(s):
    up = [0.0, 0.0, 1.0]
    forward = [1.0, 0.0, 0.0]
    side = [0.0, 1.0, 0.0]
    tl = v_add_scaled(v_add_scaled(PEDAL_L, up, 3.5), forward, -4.5)
    tr = v_add_scaled(v_add_scaled(PEDAL_R, up, 3.5), forward, -4.5)
    rl = solve_leg(s["Bip01 L Thigh"], s["Bip01 L Calf"], s["Bip01 L Foot"], s["Bip01 L Toe0"],
                   tl, forward, up, side)
    rr = solve_leg(s["Bip01 R Thigh"], s["Bip01 R Calf"], s["Bip01 R Foot"], s["Bip01 R Toe0"],
                   tr, forward, up, [-side[0], -side[1], -side[2]])
    return rl, rr


BONES = [
    ("Bip01 Pelvis", "Bip01 Spine"), ("Bip01 Spine", "Bip01 Spine1"),
    ("Bip01 Spine1", "Bip01 Spine2"), ("Bip01 Spine2", "Bip01 Neck"),
    ("Bip01 Neck", "Bip01 Head"),
    ("Bip01 Spine2", "Bip01 L Clavicle"), ("Bip01 L Clavicle", "Bip01 L UpperArm"),
    ("Bip01 L UpperArm", "Bip01 L Forearm"), ("Bip01 L Forearm", "Bip01 L Hand"),
    ("Bip01 Spine2", "Bip01 R Clavicle"), ("Bip01 R Clavicle", "Bip01 R UpperArm"),
    ("Bip01 R UpperArm", "Bip01 R Forearm"), ("Bip01 R Forearm", "Bip01 R Hand"),
    ("Bip01 Pelvis", "Bip01 L Thigh"), ("Bip01 L Thigh", "Bip01 L Calf"),
    ("Bip01 L Calf", "Bip01 L Foot"), ("Bip01 L Foot", "Bip01 L Toe0"),
    ("Bip01 Pelvis", "Bip01 R Thigh"), ("Bip01 R Thigh", "Bip01 R Calf"),
    ("Bip01 R Calf", "Bip01 R Foot"), ("Bip01 R Foot", "Bip01 R Toe0"),
]


def metrics(s):
    pel = s["Bip01 Pelvis"]
    sp2 = s["Bip01 Spine2"]
    head = s["Bip01 Head"]
    cl = s["Bip01 L Clavicle"].world_t
    cr = s["Bip01 R Clavicle"].world_t
    #twist: pelvis lateral axis vs shoulder line, about vertical
    hip_lat = v_norm([s["Bip01 L Thigh"].world_t[i] - s["Bip01 R Thigh"].world_t[i] for i in range(3)])
    sho_lat = v_norm(v_sub(cl, cr))
    twist = math.degrees(math.atan2(sho_lat[1], sho_lat[0]) - math.atan2(hip_lat[1], hip_lat[0]))
    while twist > 180: twist -= 360
    while twist < -180: twist += 360
    #torso lateral lean: pelvis->spine2 tilt in the y-z plane
    tor = v_sub(sp2.world_t, pel.world_t)
    lean = math.degrees(math.atan2(tor[1], tor[2]))
    #head lateral offset from pelvis
    head_off = head.world_t[1] - pel.world_t[1]
    return twist, lean, head_off


def pose_lines(s, proj):
    lines = []
    for a, b in BONES:
        pa, pb = s[a].world_t, s[b].world_t
        lines.append((proj(pa), proj(pb)))
    return lines


def svg_panel(title, scenes_labels, proj, extras, x0, y0, w, h, sx, sy, cx, cy):
    parts = [f'<text x="{x0 + w/2}" y="{y0 + 14}" text-anchor="middle" class="t">{title}</text>']
    colors = ["#888", "#d33"]
    for (s, label), color in zip(scenes_labels, colors):
        for (ax, ay), (bx, by) in pose_lines(s, proj):
            parts.append(
                f'<line x1="{x0 + cx + ax * sx:.1f}" y1="{y0 + cy - ay * sy:.1f}" '
                f'x2="{x0 + cx + bx * sx:.1f}" y2="{y0 + cy - by * sy:.1f}" '
                f'stroke="{color}" stroke-width="2" stroke-linecap="round"/>')
    for px, py, label in extras:
        parts.append(f'<circle cx="{x0 + cx + px * sx:.1f}" cy="{y0 + cy - py * sy:.1f}" r="3" fill="#27c"/>')
    return "".join(parts)


def main():
    nodes, order = load_skeleton()
    clips = ["RideLoop_01", "LeftBend_02", "RightBend_02", "LeftTilt_01", "RightTilt",
             "Acrobat_01_Slow_01", "OnBicycle_01_Idle"]
    panels = []
    print(f"{'clip':20} {'phase':>5} {'twist':>7} {'lean':>7} {'headY':>7} {'gripRes':>9} {'pedRes':>9}")
    for stem in clips:
        start, stop, tracks = load_clip(PACK / f"SpecialIdle_DrvCy_{stem}.kf")
        for phase in (0.25, 0.5, 0.75):
            t = start + (stop - start) * phase
            raw, _ = build_scene(nodes, order, tracks, t)
            composed, _ = build_scene(nodes, order, tracks, t)
            rl, rr = grip_pose(composed)
            pl, pr = pedal_pose(composed)
            tw, ln, hy = metrics(composed)
            print(f"{stem:20} {phase:5.2f} {tw:7.1f} {ln:7.1f} {hy:7.1f} {rl:4.1f}/{rr:4.1f} {pl:4.1f}/{pr:4.1f}")
            if phase == 0.5:
                panels.append((stem, raw, composed))
    #svg: two rows per clip, front (y-z) and side (x-z), raw grey vs composed red
    pw, ph = 240, 260
    cols = len(panels)
    svg = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{pw*cols}" height="{2*ph}" '
           f'style="background:#fff"><style>.t{{font:12px sans-serif;fill:#222}}</style>']
    for i, (stem, raw, composed) in enumerate(panels):
        front = lambda p: (-p[1], p[2])
        side = lambda p: (p[0], p[2])
        gl = [(-GRIP_L[1], GRIP_L[2], "gL"), (-GRIP_R[1], GRIP_R[2], "gR"),
              (-PEDAL_L[1], PEDAL_L[2], "pL"), (-PEDAL_R[1], PEDAL_R[2], "pR")]
        gs = [(GRIP_L[0], GRIP_L[2], "g"), (PEDAL_L[0], PEDAL_L[2], "pL"), (PEDAL_R[0], PEDAL_R[2], "pR")]
        svg.append(svg_panel(f"{stem} front", [(raw, "raw"), (composed, "composed")],
                             front, gl, i * pw, 0, pw, ph, 1.5, 1.5, pw / 2, ph - 30))
        svg.append(svg_panel(f"{stem} side", [(raw, "raw"), (composed, "composed")],
                             side, gs, i * pw, ph, pw, ph, 1.5, 1.5, pw / 2 + 20, ph - 30))
    svg.append("</svg>")
    Path("compose.svg").write_text("".join(svg))
    if DEGENERATE:
        seen = {}
        for name, c in DEGENERATE:
            seen[name] = min(seen.get(name, 0), c)
        print("degenerate aims:", seen)
    print("wrote compose.svg")


if __name__ == "__main__":
    main()
