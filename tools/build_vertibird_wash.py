"""install two continuous surface patches, retaining vanilla particle artwork.

python3 tools/build_vertibird_wash.py [--mesh path] [--bsa path]
the original hull, collision and gear sequences are preserved.
"""
import argparse
import io
import math
from pathlib import Path
import time

if not hasattr(time, "clock"):
    time.clock = time.perf_counter
from pyffi.formats.nif import NifFormat as N
from bsa_archive import BSAReader

MESH = Path("mod/meshes/drivables/vertibird/vertibird_onebody.nif")
BSA = Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa")
DONORS = ("meshes/vehicles/vertibirdencount01.nif", "meshes/effects/watersplash.nif")


def read(blob):
    data = N.Data()
    data.read(io.BytesIO(blob))
    return data


def node(name):
    obj = N.NiNode()
    obj.name = name.encode()
    obj.flags = 14
    obj.scale = 1
    obj.rotation.set_identity()
    return obj


def ring(name):
    #a hidden cylinder wall supplies outward vertex normals to the vanilla emitter
    mesh = N.NiTriShape()
    mesh.name = name.encode()
    mesh.flags = 15
    mesh.scale = 1
    mesh.rotation.set_identity()
    keep = N.NiStringExtraData()
    keep.name = b"NiStringED000"
    keep.string_data = b"NiOptimizeKeep"
    mesh.add_extra_data(keep)
    data = mesh.data = N.NiTriShapeData()
    data.num_vertices = 32
    data.has_vertices = data.has_normals = True
    data.vertices.update_size()
    data.normals.update_size()
    for i in range(32):
        angle = math.tau * (i % 16) / 16
        v, n = data.vertices[i], data.normals[i]
        v.x, v.y, v.z = 165 * math.cos(angle), 165 * math.sin(angle), 12 * (i // 16)
        n.x, n.y, n.z = math.cos(angle), math.sin(angle), 0
    data.num_triangles = 32
    data.num_triangle_points = 96
    data.has_triangles = True
    data.triangles.update_size()
    for i in range(16):
        j = (i + 1) % 16
        for t, indices in zip(data.triangles[2*i:2*i+2], ((i, j, i+16), (j, j+16, i+16))):
            t.v_1, t.v_2, t.v_3 = indices
    data.update_center_radius()
    return mesh


def particle(blob, donor_name, name, patch, water):
    #reload per system: weak targets and interpolators must never cross patches
    donor = read(blob)
    obj = next(b for b in donor.get_global_iterator()
               if isinstance(b, N.NiParticleSystem) and b.name == donor_name)
    obj.name = name.encode()
    obj.controller = None
    obj.translation.x = obj.translation.y = obj.translation.z = 0
    obj.rotation.set_identity()
    obj.scale = 1
    obj.world_space = True
    obj.flags = 14
    obj.data.bs_max_vertices = 64
    modifiers = []
    for m in obj.modifiers:
        if isinstance(m, (N.NiPSysSpawnModifier, N.NiPSysDragModifier,
                          N.NiPSysGravityModifier, N.NiPSysColliderManager)):
            continue
        m.target = obj
        m.active = True
        if isinstance(m, N.NiPSysAgeDeathModifier):
            m.spawn_on_death = False
            m.spawn_modifier = None
        if isinstance(m, N.NiPSysEmitter):
            emitter = m
            m.speed = 180 if water else 260
            m.speed_variation = 60 if water else 80
            m.initial_radius = 22 if water else 90
            m.radius_variation = 8 if water else 30
            m.life_span = 0.7 if water else 1.25
            m.life_span_variation = 0.2 if water else 0.35
            if water:
                m.emitter_object = patch
                m.radius = 180
                m.height = 8
                m.declination = 1.1
                m.declination_variation = 0.25
                m.planar_angle_variation = math.tau
            else:
                source = ring(name + "Source")
                patch.add_child(source)
                m.num_emitter_meshes = 1
                m.emitter_meshes.update_size()
                m.emitter_meshes[0] = source
        if isinstance(m, N.NiPSysGrowFadeModifier):
            m.grow_time = 0.15
            m.fade_time = 0.35
            m.base_scale = 0.6
        if isinstance(m, N.BSPSysSimpleColorModifier):
            m.fade_in_percent = 0.1
            m.fade_out_percent = 0.65
            m.colors[1].a = 0.35 if water else 0.42
        modifiers.append(m)
    obj.num_modifiers = len(modifiers)
    obj.modifiers.update_size()
    for i, m in enumerate(modifiers):
        obj.modifiers[i] = m

    birth = N.NiPSysEmitterCtlr()
    birth.flags = 72  #active, app time, loop, never manager-controlled
    birth.frequency = 1
    birth.start_time = 0
    birth.stop_time = 3600
    birth.target = obj
    birth.modifier_name = emitter.name
    birth.interpolator = N.NiFloatInterpolator()
    birth.interpolator.float_value = 0
    birth.visibility_interpolator = N.NiBoolInterpolator()
    birth.visibility_interpolator.bool_value = True
    update = N.NiPSysUpdateCtlr()
    update.flags = 72
    update.frequency = 1
    update.start_time = 0
    update.stop_time = 3600
    update.target = obj
    birth.next_controller = update
    obj.controller = birth
    patch.add_child(obj)


def install_wash(data, bsa=BSA):
    archive = BSAReader(str(bsa))
    blobs = [archive.extract(path) for path in DONORS]
    if not all(blobs):
        raise ValueError("vanilla wash donors missing")
    root = data.roots[0]
    for child in list(root.children):
        if child and child.name in (b"RotorWashL", b"RotorWashR"):
            root.remove_child(child)
    for side in "LR":
        patch = node("RotorWash" + side)
        particle(blobs[0], b"pTornadoWisps", "RotorDust" + side, patch, False)
        particle(blobs[1], b"pWater02", "RotorSpray" + side, patch, True)
        root.add_child(patch)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mesh", type=Path, default=MESH)
    parser.add_argument("--bsa", type=Path, default=BSA)
    args = parser.parse_args()
    data = read(args.mesh.read_bytes())
    install_wash(data, args.bsa)
    out = io.BytesIO()
    data.write(out)
    args.mesh.write_bytes(out.getvalue())
    print(f"installed two dust/spray patches: {args.mesh}")


if __name__ == "__main__":
    main()
