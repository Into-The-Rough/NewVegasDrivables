#!/usr/bin/env python3
#writes a sprite quad vertex buffer nif, ghoul horde by default: python3 tools/author_ghoul_sprite_batch.py [--output --layout --quads --diffuse --normal --root-name --shape-name]
import argparse
import json
import struct
from pathlib import Path

from pyffi.formats.nif import NifFormat

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "mod/meshes/drivables/horde/ghoul_run_lod_0.nif"
OUTPUT = ROOT / "mod/meshes/drivables/horde/ghoul_sprites.nif"
LAYOUT = ROOT / "tools/ghoul_sprites_layout.json"
QUADS = 6000
DIFFUSE = b"textures\\drivables\\horde\\ghoul_sprites.dds"
NORMAL = b"textures\\drivables\\horde\\ghoul_sprites_n.dds"
ALPHA_REF = 128
STENCIL_DRAW_BOTH = 19840
CT_MUTABLE = 0
TANGENT_FLAG = 0x10


def set_bit(bits, name, value):
    setattr(bits, name, value)
    return getattr(bits, name)


def parse(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, default=OUTPUT)
    parser.add_argument("--layout", type=Path, default=LAYOUT)
    parser.add_argument("--quads", type=int, default=QUADS)
    parser.add_argument("--diffuse", default=DIFFUSE.decode())
    parser.add_argument("--normal", default=NORMAL.decode())
    parser.add_argument("--root-name", default="DrvHordeGhoulSprites")
    parser.add_argument("--shape-name", default="GhoulSprites")
    parser.add_argument("--blend", action="store_true", help="soft alpha blending instead of the alpha test")
    return parser.parse_args(argv)


def main(argv=None):
    args = parse(argv)
    layout = json.loads(args.layout.read_text())
    cu = layout["cell_width_px"] / layout["atlas_width"]
    cv = layout["cell_height_px"] / layout["atlas_height"]
    data = NifFormat.Data()
    with open(SOURCE, "rb") as stream:
        data.read(stream)
    root = data.roots[0]
    shape = [b for b in data.blocks if isinstance(b, NifFormat.NiTriShape)][0]
    assert list(root.children) == [shape] and shape.skin_instance is None
    root.name = args.root_name.encode()
    shape.name = args.shape_name.encode()
    report = {"source": SOURCE.name}

    props = list(shape.properties)
    shader = [p for p in props if isinstance(p, NifFormat.BSShaderPPLightingProperty)][0]
    alpha = [p for p in props if isinstance(p, NifFormat.NiAlphaProperty)][0]
    assert any(isinstance(p, NifFormat.NiMaterialProperty) for p in props)
    assert not any(isinstance(p, NifFormat.NiStencilProperty) for p in props)
    textures = shader.texture_set.textures
    report["texture_slots_before"] = [t.decode() for t in textures]
    textures[0], textures[1] = args.diffuse.encode(), args.normal.encode()
    set_bit(shader.shader_flags, "sf_skinned", 0)

    report["alpha_before"] = {"flags": int(alpha.flags), "threshold": int(alpha.threshold)}
    if args.blend:
        #blending on, source alpha over inverse source alpha, test off
        alpha.flags = 0x00ED
        alpha.threshold = 0
    else:
        #tallgrass setup: blending off, test on, test function greater
        alpha.flags = (int(alpha.flags) & 0xE1FE) | 0x1200
        alpha.threshold = ALPHA_REF

    stencil = NifFormat.NiStencilProperty()
    stencil.flags = STENCIL_DRAW_BOTH
    stencil.stencil_ref = 0
    stencil.stencil_mask = 0xFFFFFFFF
    shape.num_properties = len(props) + 1
    shape.properties.update_size()
    for i, p in enumerate(props + [stencil]):
        shape.properties[i] = p

    d = shape.data
    count = args.quads * 4
    d.num_vertices = count
    d.has_vertices = True
    d.has_normals = True
    d.has_vertex_colors = False
    d.num_uv_sets = 1
    d.extra_vectors_flags = TANGENT_FLAG
    d.consistency_flags = CT_MUTABLE
    d.additional_data = None
    d.keep_flags = 0
    d.compress_flags = 0
    for arr in (d.vertices, d.normals, d.tangents, d.bitangents, d.uv_sets, d.vertex_colors):
        arr.update_size()
    corners = [((-0.5, 0.0, -0.5), (0.0, cv)), ((0.5, 0.0, -0.5), (cu, cv)),
               ((0.5, 0.0, 0.5), (cu, 0.0)), ((-0.5, 0.0, 0.5), (0.0, 0.0))]
    #fnv stores dP/dv in the tangents array and dP/du in the bitangents array, as the ghoul source does
    for i in range(count):
        (x, y, z), (u, v) = corners[i & 3]
        p, n, t, b, uv = d.vertices[i], d.normals[i], d.tangents[i], d.bitangents[i], d.uv_sets[0][i]
        p.x, p.y, p.z = x, y, z
        n.x, n.y, n.z = 0.0, -1.0, 0.0
        t.x, t.y, t.z = 0.0, 0.0, -1.0
        b.x, b.y, b.z = 1.0, 0.0, 0.0
        uv.u, uv.v = u, v
    tris = []
    for q in range(args.quads):
        k = 4 * q
        tris += [(k, k + 1, k + 2), (k, k + 2, k + 3)]
    d.set_triangles(tris)
    d.num_match_groups = 0
    d.match_groups.update_size()
    d.center.x = d.center.y = d.center.z = 0.0
    d.radius = 1.0

    args.output.parent.mkdir(parents=True, exist_ok=True)
    with open(args.output, "wb") as stream:
        data.write(stream)
    verify(report, args.output, args.quads)


def verify(report, output, quads):
    raw = output.read_bytes()
    data = NifFormat.Data()
    with open(output, "rb") as stream:
        data.read(stream)
    shape = [b for b in data.blocks if isinstance(b, NifFormat.NiTriShape)][0]
    d = shape.data
    shader = [p for p in shape.properties if isinstance(p, NifFormat.BSShaderPPLightingProperty)][0]
    alpha = [p for p in shape.properties if isinstance(p, NifFormat.NiAlphaProperty)][0]
    stencil = [p for p in shape.properties if isinstance(p, NifFormat.NiStencilProperty)][0]
    #run boundaries are unambiguous where a uniform run alone would repeat
    vertices_end = raw.rfind(struct.pack("<6f", 0.5, 0.0, 0.5, -0.5, 0.0, 0.5)) + 24
    normals_at = raw.find(struct.pack("<3f", 0.0, -1.0, 0.0), vertices_end)
    tangent_at = raw.find(struct.pack("<6f", 0.0, -1.0, 0.0, 0.0, 0.0, -1.0)) + 12
    bitangent_at = raw.find(struct.pack("<6f", 0.0, 0.0, -1.0, 1.0, 0.0, 0.0)) + 12
    assert d.num_vertices == 4 * quads and d.num_triangles == 2 * quads and shader.shader_flags.sf_skinned == 0
    assert tangent_at == normals_at + 12 * 4 * quads and bitangent_at == tangent_at + 12 * 4 * quads, (normals_at, tangent_at, bitangent_at)
    report.update({
        "version": hex(data.version), "user_version": data.user_version, "user_version_2": data.user_version_2,
        "blocks": [f"{i} {type(b).__name__} {getattr(b, 'name', b'').decode()}" for i, b in enumerate(data.blocks)],
        "file_bytes": len(raw),
        "num_vertices": d.num_vertices, "num_triangles": d.num_triangles, "num_triangle_points": d.num_triangle_points,
        "num_uv_sets": d.num_uv_sets, "extra_vectors_flags": d.extra_vectors_flags,
        "bs_num_uv_sets_ushort": hex(d.num_uv_sets | d.extra_vectors_flags << 8),
        "consistency_flags": d.consistency_flags, "has_normals": bool(d.has_normals),
        "has_vertex_colors": bool(d.has_vertex_colors), "additional_data": d.additional_data,
        "num_match_groups": d.num_match_groups, "center": [d.center.x, d.center.y, d.center.z], "radius": d.radius,
        "array_offsets": {"normals": normals_at, "tangents": tangent_at, "bitangents": bitangent_at},
        "texture_slots_after": [t.decode() for t in shader.texture_set.textures],
        "shader_type": shader.shader_type,
        "shader_flags_set": [n for n in shader.shader_flags._names if getattr(shader.shader_flags, n)],
        "shader_flags_2_set": [n for n in shader.shader_flags_2._names if getattr(shader.shader_flags_2, n)],
        "alpha_after": {"flags": int(alpha.flags), "threshold": int(alpha.threshold)},
        "stencil": {"flags": int(stencil.flags), "draw_mode": (int(stencil.flags) >> 10) & 3,
                    "ref": int(stencil.stencil_ref), "mask": hex(stencil.stencil_mask)},
        "first_quad": [(d.vertices[i].x, d.vertices[i].y, d.vertices[i].z, d.uv_sets[0][i].u, d.uv_sets[0][i].v) for i in range(4)],
        "first_triangles": [tuple(t) for t in d.get_triangles()[:2]],
    })
    print(json.dumps(report, indent=1))


if __name__ == "__main__":
    main()
