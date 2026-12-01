from pathlib import Path
import xml.etree.ElementTree as ET


def _tuples(values, stride):
    return [tuple(values[index:index + stride]) for index in range(0, len(values), stride)]


def read_dae(path):
    path = Path(path)
    root = ET.parse(path).getroot()
    namespace = {"c": root.tag.partition("}")[0].lstrip("{")}
    mesh = root.find(".//c:library_geometries/c:geometry/c:mesh", namespace)
    if mesh is None:
        raise RuntimeError(f"{path} contains no geometry mesh")

    sources = {}
    for source in mesh.findall("c:source", namespace):
        values_node = source.find("c:float_array", namespace)
        accessor = source.find("c:technique_common/c:accessor", namespace)
        if values_node is None or accessor is None:
            continue
        values = [float(value) for value in (values_node.text or "").split()]
        stride = int(accessor.attrib.get("stride", "1"))
        sources[source.attrib["id"]] = _tuples(values, stride)

    vertices_sources = {}
    for vertices in mesh.findall("c:vertices", namespace):
        for item in vertices.findall("c:input", namespace):
            vertices_sources[(vertices.attrib["id"], item.attrib["semantic"])] = item.attrib["source"].lstrip("#")

    positions = None
    faces = []
    corner_normals = []
    corner_uvs = []
    for polylist in mesh.findall("c:polylist", namespace):
        inputs = {}
        vertex_source = None
        for item in polylist.findall("c:input", namespace):
            semantic = item.attrib["semantic"]
            source = item.attrib["source"].lstrip("#")
            if semantic == "VERTEX":
                vertex_source = source
                source = vertices_sources[(source, "POSITION")]
            inputs[semantic] = (int(item.attrib.get("offset", "0")), source)

        stride = max(offset for offset, _ in inputs.values()) + 1
        indices = [int(value) for value in polylist.findtext("c:p", default="", namespaces=namespace).split()]
        counts = [int(value) for value in polylist.findtext("c:vcount", default="", namespaces=namespace).split()]
        if positions is None:
            positions = sources[inputs["VERTEX"][1]]
        position_offset = inputs["VERTEX"][0]
        normal_input = inputs.get("NORMAL")
        uv_input = inputs.get("TEXCOORD")
        if vertex_source and normal_input is None:
            source = vertices_sources.get((vertex_source, "NORMAL"))
            if source:
                normal_input = (position_offset, source)
        if vertex_source and uv_input is None:
            source = vertices_sources.get((vertex_source, "TEXCOORD"))
            if source:
                uv_input = (position_offset, source)

        cursor = 0
        for count in counts:
            face = []
            normals = []
            uvs = []
            for corner in range(count):
                base = cursor + corner * stride
                face.append(indices[base + position_offset])
                if normal_input:
                    normals.append(sources[normal_input[1]][indices[base + normal_input[0]]][:3])
                if uv_input:
                    uvs.append(sources[uv_input[1]][indices[base + uv_input[0]]][:2])
            cursor += count * stride
            if count == 3:
                faces.append(tuple(face))
                corner_normals.extend(normals)
                corner_uvs.extend(uvs)
            else:
                for index in range(1, count - 1):
                    faces.append((face[0], face[index], face[index + 1]))
                    if normals:
                        corner_normals.extend((normals[0], normals[index], normals[index + 1]))
                    if uvs:
                        corner_uvs.extend((uvs[0], uvs[index], uvs[index + 1]))

    if positions is None or not faces:
        raise RuntimeError(f"{path} contains no polygon data")
    return positions, faces, corner_normals, corner_uvs


def read_dae_scene(path):
    path = Path(path)
    root = ET.parse(path).getroot()
    namespace = {"c": root.tag.partition("}")[0].lstrip("{")}
    materials = {}
    for instance in root.findall(".//c:library_visual_scenes//c:instance_geometry", namespace):
        binding = instance.find(".//c:instance_material", namespace)
        if binding is not None:
            materials[instance.attrib["url"].lstrip("#")] = binding.attrib["target"].lstrip("#")

    geometries = []
    for geometry in root.findall(".//c:library_geometries/c:geometry", namespace):
        mesh = geometry.find("c:mesh", namespace)
        if mesh is None:
            continue
        sources = {}
        for source in mesh.findall("c:source", namespace):
            values_node = source.find("c:float_array", namespace)
            accessor = source.find("c:technique_common/c:accessor", namespace)
            if values_node is None or accessor is None:
                continue
            values = [float(value) for value in (values_node.text or "").split()]
            stride = int(accessor.attrib.get("stride", "1"))
            sources[source.attrib["id"]] = _tuples(values, stride)

        vertices_sources = {}
        for vertices in mesh.findall("c:vertices", namespace):
            for item in vertices.findall("c:input", namespace):
                vertices_sources[(vertices.attrib["id"], item.attrib["semantic"])] = item.attrib["source"].lstrip("#")

        positions = None
        faces = []
        corner_normals = []
        corner_uvs = []
        primitives = list(mesh.findall("c:polylist", namespace)) + list(mesh.findall("c:triangles", namespace))
        for primitive in primitives:
            inputs = {}
            vertex_source = None
            for item in primitive.findall("c:input", namespace):
                semantic = item.attrib["semantic"]
                source = item.attrib["source"].lstrip("#")
                if semantic == "VERTEX":
                    vertex_source = source
                    source = vertices_sources[(source, "POSITION")]
                inputs[semantic] = (int(item.attrib.get("offset", "0")), source)
            if not inputs:
                continue
            stride = max(offset for offset, _ in inputs.values()) + 1
            indices = [int(value) for value in primitive.findtext("c:p", default="", namespaces=namespace).split()]
            if primitive.tag.endswith("triangles"):
                counts = [3] * int(primitive.attrib.get("count", "0"))
            else:
                counts = [int(value) for value in primitive.findtext("c:vcount", default="", namespaces=namespace).split()]
            if positions is None:
                positions = sources[inputs["VERTEX"][1]]
            position_offset = inputs["VERTEX"][0]
            normal_input = inputs.get("NORMAL")
            uv_input = inputs.get("TEXCOORD")
            if vertex_source and normal_input is None:
                source = vertices_sources.get((vertex_source, "NORMAL"))
                if source:
                    normal_input = (position_offset, source)
            if vertex_source and uv_input is None:
                source = vertices_sources.get((vertex_source, "TEXCOORD"))
                if source:
                    uv_input = (position_offset, source)

            cursor = 0
            for count in counts:
                face = []
                normals = []
                uvs = []
                for corner in range(count):
                    base = cursor + corner * stride
                    face.append(indices[base + position_offset])
                    if normal_input:
                        normals.append(sources[normal_input[1]][indices[base + normal_input[0]]][:3])
                    if uv_input:
                        uvs.append(sources[uv_input[1]][indices[base + uv_input[0]]][:2])
                cursor += count * stride
                for index in range(1, count - 1):
                    faces.append((face[0], face[index], face[index + 1]))
                    if normals:
                        corner_normals.extend((normals[0], normals[index], normals[index + 1]))
                    if uvs:
                        corner_uvs.extend((uvs[0], uvs[index], uvs[index + 1]))
        if positions is None or not faces:
            raise RuntimeError(f"{path} geometry {geometry.attrib.get('id')} has no polygon data")
        identifier = geometry.attrib["id"]
        geometries.append({
            "id": identifier,
            "name": geometry.attrib.get("name", identifier),
            "material": materials.get(identifier),
            "positions": positions,
            "faces": faces,
            "corner_normals": corner_normals,
            "corner_uvs": corner_uvs,
        })
    if not geometries:
        raise RuntimeError(f"{path} contains no geometry meshes")
    return geometries
