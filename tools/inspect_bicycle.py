import argparse
import json
import sys

import bpy
import mathutils


def parse_args():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--input", required=True)
    parser.add_argument("--report", required=True)
    return parser.parse_args(args)


def loose_parts(mesh):
    parent = list(range(len(mesh.vertices)))

    def find(value):
        while parent[value] != value:
            parent[value] = parent[parent[value]]
            value = parent[value]
        return value

    def union(left, right):
        left = find(left)
        right = find(right)
        if left != right:
            parent[right] = left

    for edge in mesh.edges:
        union(edge.vertices[0], edge.vertices[1])

    groups = {}
    for vertex in mesh.vertices:
        root = find(vertex.index)
        groups.setdefault(root, []).append(vertex.co.copy())

    result = []
    for vertices in groups.values():
        minimum = [min(vertex[i] for vertex in vertices) for i in range(3)]
        maximum = [max(vertex[i] for vertex in vertices) for i in range(3)]
        centre = [(minimum[i] + maximum[i]) * 0.5 for i in range(3)]
        result.append({
            "vertices": len(vertices),
            "minimum": minimum,
            "maximum": maximum,
            "centre": centre,
            "dimensions": [maximum[i] - minimum[i] for i in range(3)],
        })
    result.sort(key=lambda item: item["vertices"], reverse=True)
    return result


def main():
    args = parse_args()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=args.input)

    meshes = []
    for obj in bpy.context.scene.objects:
        if obj.type != "MESH":
            continue
        mesh = obj.data
        meshes.append({
            "name": obj.name,
            "vertices": len(mesh.vertices),
            "edges": len(mesh.edges),
            "polygons": len(mesh.polygons),
            "location": list(obj.location),
            "rotation": list(obj.rotation_euler),
            "scale": list(obj.scale),
            "dimensions": list(obj.dimensions),
            "materials": [slot.material.name if slot.material else None for slot in obj.material_slots],
            "loose_parts": loose_parts(mesh),
        })

    report = {
        "objects": [
            {
                "name": obj.name,
                "type": obj.type,
                "parent": obj.parent.name if obj.parent else None,
                "children": [child.name for child in obj.children],
                "location": list(obj.location),
                "rotation": list(obj.rotation_euler),
                "scale": list(obj.scale),
                "matrix_world": [list(row) for row in obj.matrix_world],
                "world_bounds": [
                    list(obj.matrix_world @ mathutils.Vector(corner))
                    for corner in obj.bound_box
                ] if obj.type == "MESH" else None,
            }
            for obj in bpy.context.scene.objects
        ],
        "meshes": meshes,
        "materials": [
            {
                "name": material.name,
                "nodes": [
                    {
                        "name": node.name,
                        "type": node.type,
                        "image": node.image.name if node.type == "TEX_IMAGE" and node.image else None,
                    }
                    for node in material.node_tree.nodes
                ] if material.use_nodes else [],
                "links": [
                    {
                        "from_node": link.from_node.name,
                        "from_socket": link.from_socket.name,
                        "to_node": link.to_node.name,
                        "to_socket": link.to_socket.name,
                    }
                    for link in material.node_tree.links
                ] if material.use_nodes else [],
            }
            for material in bpy.data.materials
        ],
        "images": [
            {
                "name": image.name,
                "size": list(image.size),
                "filepath": image.filepath,
                "packed": image.packed_file is not None,
            }
            for image in bpy.data.images
        ],
    }
    with open(args.report, "w", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2)
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
