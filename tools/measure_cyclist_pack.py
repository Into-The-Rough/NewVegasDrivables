import math
import sys
from pathlib import Path

from pyffi.formats.nif import NifFormat

SKELETON = Path("/mnt/d/plugins/DrivablesNVSE/assets/work/wheelchair/rider_sources/vanilla_skeleton.nif")
PACK = Path("/mnt/d/plugins/DrivablesNVSE/mod/meshes/characters/_male/idleanims/drivables/cyclist_pack")
SAMPLES = 16


def mat_from_pyffi(m):
    return [[m.m_11, m.m_12, m.m_13], [m.m_21, m.m_22, m.m_23], [m.m_31, m.m_32, m.m_33]]


def mat_mul(a, b):
    return [[sum(a[r][k] * b[k][c] for k in range(3)) for c in range(3)] for r in range(3)]


def mat_vec(m, v):
    return [sum(m[r][k] * v[k] for k in range(3)) for r in range(3)]


def vec_add(a, b):
    return [a[i] + b[i] for i in range(3)]


def quat_to_mat(w, x, y, z):
    n = math.sqrt(w * w + x * x + y * y + z * z)
    if n < 1e-9:
        return [[1, 0, 0], [0, 1, 0], [0, 0, 1]]
    w, x, y, z = w / n, x / n, y / n, z / n
    return [
        [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
        [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
        [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
    ]


def load_skeleton():
    data = NifFormat.Data()
    with SKELETON.open("rb") as stream:
        data.read(stream)
    nodes = {}
    order = []

    def walk(node, parent):
        if not isinstance(node, NifFormat.NiNode):
            return
        name = node.name.decode() if isinstance(node.name, bytes) else str(node.name)
        nodes[name] = {
            "parent": parent,
            "trans": [node.translation.x, node.translation.y, node.translation.z],
            "rot": mat_from_pyffi(node.rotation),
            "scale": node.scale,
        }
        order.append(name)
        for child in node.children:
            walk(child, name)

    for root in data.roots:
        walk(root, None)
    return nodes, order


def sample_keyed(keys, t, dim):
    if not keys:
        return None
    prev = keys[0]
    for key in keys:
        if key[0] > t:
            break
        prev = key
    return prev[1:]


def load_clip(path):
    data = NifFormat.Data()
    with path.open("rb") as stream:
        data.read(stream)
    seq = data.roots[0]
    assert isinstance(seq, NifFormat.NiControllerSequence)
    tracks = {}
    for block in seq.controlled_blocks:
        name = block.get_node_name()
        if isinstance(name, bytes):
            name = name.decode()
        interp = block.interpolator
        if interp is None:
            continue
        rot_keys = []
        trans_keys = []
        idata = interp.data
        if idata is not None:
            if idata.rotation_type == 2:
                for key in idata.quaternion_keys:
                    rot_keys.append((key.time, key.value.w, key.value.x, key.value.y, key.value.z))
            for key in idata.translations.keys:
                trans_keys.append((key.time, key.value.x, key.value.y, key.value.z))
        const_rot = (interp.rotation.w, interp.rotation.x, interp.rotation.y, interp.rotation.z)
        const_trans = (interp.translation.x, interp.translation.y, interp.translation.z)
        tracks[name] = (rot_keys, trans_keys, const_rot, const_trans)
    return seq.start_time, seq.stop_time, tracks


def fk_at(nodes, order, tracks, t):
    world = {}
    for name in order:
        info = nodes[name]
        local_rot = info["rot"]
        local_trans = info["trans"]
        if name in tracks:
            rot_keys, trans_keys, const_rot, const_trans = tracks[name]
            rk = sample_keyed(rot_keys, t, 4)
            if rk is not None:
                local_rot = quat_to_mat(*rk)
            elif not any(math.isnan(v) for v in const_rot):
                local_rot = quat_to_mat(*const_rot)
            tk = sample_keyed(trans_keys, t, 3)
            if tk is not None:
                local_trans = list(tk)
            elif not any(math.isnan(v) for v in const_trans):
                local_trans = list(const_trans)
        parent = info["parent"]
        if parent is None or parent not in world:
            world[name] = (local_rot, list(local_trans))
        else:
            prot, ptrans = world[parent]
            world[name] = (mat_mul(prot, local_rot), vec_add(ptrans, mat_vec(prot, local_trans)))
    return world


def main():
    nodes, order = load_skeleton()
    print("rest pelvis z", round(nodes["Bip01 Pelvis"]["trans"][2] + nodes["Bip01 NonAccum"]["trans"][2] + nodes["Bip01"]["trans"][2], 2))
    rows = []
    for path in sorted(PACK.glob("*.kf")):
        start, stop, tracks = load_clip(path)
        pelvis_z = []
        face = []
        sho_dz = []
        hand_dz = []
        reach = []
        for i in range(SAMPLES):
            t = start + (stop - start) * i / max(SAMPLES - 1, 1)
            world = fk_at(nodes, order, tracks, t)
            pel = world["Bip01 Pelvis"][1]
            hl = world["Bip01 L Hand"][1]
            hr = world["Bip01 R Hand"][1]
            cl = world["Bip01 L Clavicle"][1]
            cr = world["Bip01 R Clavicle"][1]
            pelvis_z.append(pel[2])
            mid = [(hl[k] + hr[k]) * 0.5 for k in range(3)]
            dx, dy = mid[0] - pel[0], mid[1] - pel[1]
            face.append(math.degrees(math.atan2(dy, dx)))
            sho_dz.append(cl[2] - cr[2])
            hand_dz.append(hl[2] - hr[2])
            reach.append(math.hypot(dx, dy))
        mean = lambda xs: sum(xs) / len(xs)
        # circular mean for facing
        fs = mean([math.sin(math.radians(a)) for a in face])
        fc = mean([math.cos(math.radians(a)) for a in face])
        rows.append((
            path.stem.replace("SpecialIdle_DrvCy_", ""),
            mean(pelvis_z), min(pelvis_z), max(pelvis_z), pelvis_z[0],
            math.degrees(math.atan2(fs, fc)),
            mean(sho_dz), mean(hand_dz), mean(reach),
        ))
    print(f"{'clip':32} {'pelZmean':>8} {'pelZmin':>8} {'pelZmax':>8} {'pelZ@0':>8} {'facing':>8} {'shoLdz':>7} {'handLdz':>8} {'reach':>6}")
    for r in rows:
        print(f"{r[0]:32} {r[1]:8.2f} {r[2]:8.2f} {r[3]:8.2f} {r[4]:8.2f} {r[5]:8.1f} {r[6]:7.2f} {r[7]:8.2f} {r[8]:6.1f}")


if __name__ == "__main__":
    main()
