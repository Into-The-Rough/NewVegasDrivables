import hashlib
import pickle
import struct
import sys
import zlib
from pathlib import Path

import numpy as np

from road_network.plugin_cache import contribution
from road_network.sources import identity


def ground_records(name, path, raw, world, PluginFile, decode_vhgt):
    """the plugin's edits to the world's cells, land and navmeshes, resolved against nothing but its own masters"""
    plugin = PluginFile(path)
    edits = []

    def key(fid):
        return identity(name, plugin.masters, fid)

    def fields(info):
        body = raw[info.offset+24:info.offset+24+info.data_size]
        if info.flags & 0x40000:
            body = zlib.decompress(body[4:])
        return [(s.type, s.data) for s in plugin._parse_subrecords(body)]

    for kind in ("LTEX", "TXST"):
        for fid in plugin.type_index[kind]:
            info = plugin.records[fid]
            values = dict(fields(info))
            edits.append((kind, key(fid), dict(edid=info.edid or "", values=values,
                texture=key(struct.unpack("<I", values["TNAM"])[0]) if kind == "LTEX" and "TNAM" in values else None)))
    own = set()
    for wid, children in plugin.worldspace_cells.items():
        for cell in children:
            if key(wid) != world:
                continue
            own.add(key(cell))
            if plugin.records[cell].flags & 0x20:
                edits.append(("cell deleted", key(cell)))
                continue
            values = dict(fields(plugin.records[cell]))
            if "XCLC" in values:
                edits.append(("cell", key(cell), struct.unpack_from("<ii", values["XCLC"])))
    for offset, size, kind, label in plugin.grup_offsets:
        if kind != 9:
            continue
        cell = key(struct.unpack("<I", label)[0])
        if cell not in own:
            continue
        position = offset+24
        while position < offset+size:
            signature = raw[position:position+4]
            length = struct.unpack_from("<I", raw, position+4)[0]
            if signature == b"LAND":
                fid = struct.unpack_from("<I", raw, position+12)[0]
                info = plugin.records[fid]
                if info.flags & 0x20:
                    edits.append(("land deleted", cell))
                else:
                    records = fields(info)
                    values = dict(records)
                    if "VHGT" in values:
                        paint = []
                        for field, data in records:
                            if field in ("BTXT", "ATXT"):
                                ltex, quadrant, _, layer = struct.unpack("<IBBh", data)
                                paint.append([field, key(ltex), quadrant, layer, None])
                            elif field == "VTXT" and paint:
                                paint[-1][-1] = data
                        edits.append(("land", cell, dict(heights=np.asarray(decode_vhgt(values["VHGT"])[1]),
                                                         paint=paint, source=name)))
            position += length if signature == b"GRUP" else 24+length
        if position != offset+size:
            raise ValueError("invalid cell group")
    for fid in plugin.type_index["NAVM"]:
        info = plugin.records[fid]
        if info.flags & 0x20:
            edits.append(("navmesh deleted", key(fid)))
            continue
        values = dict(fields(info))
        if len(values.get("DATA", b"")) < 24:
            continue
        cell, vertices_count, triangles_count = struct.unpack_from("<III", values["DATA"])
        if key(cell) not in own:
            continue
        if len(values.get("NVVX", b"")) != vertices_count*12 or len(values.get("NVTR", b"")) != triangles_count*16:
            raise ValueError(f"invalid navmesh arrays: {key(fid)}")
        vertices = np.frombuffer(values["NVVX"], dtype="<f4").reshape(-1, 3)
        records = np.frombuffer(values["NVTR"], dtype="<u2").reshape(-1, 8)
        indices = records[:, :3]
        if len(indices) and indices.max() >= len(vertices):
            raise ValueError(f"invalid navmesh vertex: {key(fid)}")
        triangles = vertices[indices].astype(float)
        portals = triangles[:, [[0, 1], [1, 2], [2, 0]]].copy()
        external = [(key(target), triangle) for _, target, triangle in
                    struct.iter_unpack("<IIH", values.get("NVEX", b""))]
        if len(external) != struct.unpack_from("<I", values["DATA"], 12)[0]:
            raise ValueError(f"invalid navmesh external links: {key(fid)}")
        #the pathing mesh can use either winding; its geometry supplies walkable support, not road identity.
        normals = np.cross(triangles[:, 1]-triangles[:, 0], triangles[:, 2]-triangles[:, 0])
        reverse = normals[:, 2] < 0
        triangles[reverse] = triangles[reverse, ::-1]
        edits.append(("navmesh", key(fid), dict(cell=key(cell), triangles=triangles, portals=portals,
                                               sides=records[:, 3:6].view("<i2").copy(),
                                               flags=records[:, 6].copy(), external=external)))
    return edits


def read_ground(inputs, world, espfmt, cache):
    sys.path.insert(0, str(espfmt))
    from espfmt.parser import PluginFile
    from worldgen.land import decode_vhgt

    digest = hashlib.sha256((world + repr([(i["name"], i["sha256"]) for i in inputs])).encode()).hexdigest()
    path = cache / f"ground-v3-{digest}.pickle"
    if path.exists():
        with path.open("rb") as stream:
            return pickle.load(stream)
    cells, tiles, meshes, textures, texture_sets = {}, {}, {}, {}, {}
    for source in inputs:
        def parse():
            raw = Path(source["path"]).read_bytes()
            if hashlib.sha256(raw).hexdigest() != source["sha256"]:
                raise ValueError(f"Changed plugin: {source['name']}; rescan the active profile")
            return ground_records(source["name"], source["path"], raw, world, PluginFile, decode_vhgt)

        for edit in contribution(cache, f"ground-v1-{world}", source["name"], source["sha256"], parse):
            kind, target = edit[0], edit[1]
            if kind == "LTEX":
                textures[target] = edit[2]
            elif kind == "TXST":
                texture_sets[target] = edit[2]
            elif kind == "cell deleted":
                old = cells.pop(target, None)
                if old is not None:
                    tiles.pop(old, None)
            elif kind == "cell":
                cells[target] = edit[2]
            elif kind == "land deleted":
                if target in cells:
                    tiles.pop(cells[target], None)
            elif kind == "land":
                if target in cells:
                    tiles[cells[target]] = edit[2]
            elif kind == "navmesh deleted":
                meshes.pop(target, None)
            elif kind == "navmesh":
                if edit[2]["cell"] in cells:
                    meshes[target] = edit[2]
        print(f"ground {source['name']}: {len(tiles)} cells, {len(meshes)} navmeshes", flush=True)
    meshes = {key: mesh for key, mesh in meshes.items() if mesh['cell'] in cells}
    result = dict(tiles=tiles, meshes=meshes, textures=textures, texture_sets=texture_sets,
                  inputs=inputs, world=world)
    with path.open("wb") as stream:
        pickle.dump(result, stream)
    return result


def heights(tiles, xy):
    result = np.full(len(xy), np.nan)
    cells = np.floor(xy/4096).astype(int)
    unique, inverse = np.unique(cells, axis=0, return_inverse=True)
    for index, cell in enumerate(unique):
        tile = tiles.get(tuple(cell))
        if tile is None:
            continue
        take = np.flatnonzero(inverse == index)
        position = xy[take]/128-cell*32
        base = np.floor(position).astype(int)
        fraction = position-base
        x, y = base.T
        tx, ty = fraction.T
        h = tile["heights"]
        result[take] = h[y, x]*(1-tx)*(1-ty)+h[y, x+1]*tx*(1-ty)+h[y+1, x]*(1-tx)*ty+h[y+1, x+1]*tx*ty
    return result


def painted_road_textures():
    """the diffuse paths the plugin's road classifier counts as road, [Advanced] sRoadLandTextures"""
    ini = Path(__file__).resolve().parents[2] / "config/NewVegasDrivables.ini"
    for line in ini.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.strip().lower().startswith("sroadlandtextures="):
            return [v.strip().lower().replace("/", "\\") for v in line.split("=", 1)[1].split(",") if v.strip()]
    return []


def road_paint(ground, xy):
    road_textures = set()
    painted = painted_road_textures()
    for key, record in ground["textures"].items():
        texture = ground["texture_sets"].get(record["texture"], {})
        diffuse = texture.get("values", {}).get("TX00", b"")
        diffuse = (diffuse.decode("latin-1") if isinstance(diffuse, bytes) else str(diffuse)).lower().replace("/", "\\")
        name = record["edid"].lower() + diffuse
        if any(term in name for term in ("road", "path", "trail")) or any(path in diffuse for path in painted):
            road_textures.add(key)
    grids = {}
    for cell, tile in ground["tiles"].items():
        if not any(layer[1] in road_textures for layer in tile["paint"]):
            continue
        weights = np.zeros((33, 33))
        for quadrant in range(4):
            base = None
            road, overlay = np.zeros((17, 17)), np.zeros((17, 17))
            for kind, texture, quad, _, data in tile["paint"]:
                if quad != quadrant:
                    continue
                if kind == "BTXT":
                    base = texture
                elif data:
                    for index, _, weight in struct.iter_unpack("<HHf", data):
                        if index > 288 or not np.isfinite(weight) or not 0 <= weight <= 1:
                            raise ValueError("invalid LAND texture weight")
                        y, x = divmod(index, 17)
                        overlay[y, x] += weight
                        if texture in road_textures:
                            road[y, x] += weight
            if base in road_textures:
                road += np.maximum(0, 1-overlay)
            x, y = (quadrant % 2)*16, (quadrant // 2)*16
            weights[y:y+17, x:x+17] = np.maximum(weights[y:y+17, x:x+17], np.minimum(1, road))
        grids[cell] = dict(heights=weights)
    result = heights(grids, xy)
    return np.nan_to_num(result)
