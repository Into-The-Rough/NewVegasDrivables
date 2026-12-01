"""Extract the supplied FO4 APC geometry with its authored normals (Windows Blender)."""
import json
import sys
from pathlib import Path
import numpy as np
import nifgen.formats.nif as N

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'assets/source/marine-apc/original'
result = []
for filename in ('MarineAPCClosed.nif','MarineAPCNoDoors.nif','MarineAPCOpen.nif'):
    with (SOURCE / filename).open('rb') as stream:
        data = N.NifFile.from_stream(stream)
    root = data.roots[0]
    for shape in root.tree():
        if type(shape).__name__ != 'BSTriShape':
            continue
        transform = shape.get_transform(root)
        matrix = np.array(transform.as_list(), dtype=float)
        vertices = np.array([[v.vertex.x, v.vertex.y, v.vertex.z] for v in shape.vertex_data])
        normals = np.array([[v.normal.x, v.normal.y, v.normal.z] for v in shape.vertex_data])
        vertices = vertices @ matrix[:3,:3] + matrix[3,:3]
        normals = normals @ matrix[:3,:3]
        normals /= np.linalg.norm(normals,axis=1)[:,None]
        result.append(dict(file=filename, name=str(shape.name), vertices=vertices.tolist(),
            normals=normals.tolist(), uvs=[[float(v.uv.u),float(v.uv.v)] for v in shape.vertex_data],
            triangles=[[int(t.v_1),int(t.v_2),int(t.v_3)] for t in shape.triangles]))
output = ROOT / 'assets/source/marine-apc/geometry.json'
output.write_text(json.dumps(result,separators=(',',':'))+'\n',encoding='utf-8',newline='\n')
print(output, [(x['name'],len(x['triangles'])) for x in result])
