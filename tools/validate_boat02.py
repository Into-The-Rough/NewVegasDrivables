"""Check the boat's engine asset, configuration, and additive placement contracts."""
import configparser
import json
import math
import struct
import time
from pathlib import Path
if not hasattr(time, "clock"): time.clock = time.perf_counter
import numpy as np
from scipy.spatial import ConvexHull
from pyffi.formats.nif import NifFormat as N
from bsa_archive import BSAReader
from build_vertibird_onebody import load
from make_esp import manifest_records, value_bytes

ROOT = Path(__file__).resolve().parents[1]


def check():
    ini = configparser.ConfigParser(interpolation=None)
    ini.optionxform = str
    ini.read(ROOT / "config/NewVegasDrivables.ini")
    c = ini["Vehicle35"]
    assert c["sPrompt"] == "Pilot Old Rusty Boat"
    for key in ("bBoat", "bOneBody", "bHavokDrive", "bFuel", "bHasRadio"):
        assert c.getint(key) == 1, key
    for key in ("bNodeWheels", "bBoost", "bTyrePop", "bAnimatedDoors"):
        assert c.getint(key) == 0, key
    assert c.getint("iNumCompanions") == 3
    assert c["sPassengerIdleID"] == c["sPassenger2IdleID"] == "000E0D"
    assert c["sPassenger3IdleID"] == "000C12"
    assert (c["sDriverIdleID"], c["sDriverIdleLeftID"], c["sDriverIdleRightID"]) == ("47B49E", "47B4A3", "47B4A4")
    assert c.getfloat("fHelmTurn") > 0
    assert c["sPassenger3Skeleton"].lower() == r"creatures\dog\skeleton.nif"
    ids = [int(c["sForm"].split("|")[1], 16) | 0x01000000,
        int(c["sHulkID"], 16) | 0x01000000]
    manifest = json.loads((ROOT / "tools/esp_manifest.json").read_text())
    records = {int(r["form_id"], 16): r for r in manifest_records(manifest)}
    textures = [BSAReader(Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data") / file)
        for file in ("Fallout - Textures.bsa", "Fallout - Textures2.bsa")]
    for fid in ids:
        record = records[fid]
        assert record["signature"] == "CONT"
        sub = {s["type"]: value_bytes(s) for s in record["subrecords"]}
        assert sub["FULL"].decode().rstrip("\0") == ("Old Rusty Boat" if fid == ids[0] else "Old Rusty Boat Wreck")
        path = ROOT / "mod/meshes" / sub["MODL"].decode().rstrip("\0").replace("\\", "/")
        data = load(path)
        root = data.roots[0]
        nodes = list(root.tree())
        bodies = [node for node in nodes if isinstance(node, N.bhkRigidBody)]
        assert len(bodies) == 1
        body = bodies[0]
        assert body is root.collision_object.body
        assert body.mass == c.getfloat("fMass") and body.mass > 0
        assert int(body.motion_system) == 3 and int(body.quality_type) == 5
        assert int(body.havok_col_filter.layer) == 35
        assert int(body.havok_col_filter_copy.layer) == 35
        assert isinstance(body.shape, N.bhkListShape)
        assert 5 <= body.shape.num_sub_shapes <= 96
        for part in body.shape.sub_shapes:
            assert isinstance(part, N.bhkConvexVerticesShape)
            assert 4 <= part.num_vertices <= 64 and part.num_normals <= 128
            vertices = np.array([v.as_list()[:3] for v in part.vertices])
            planes = np.array([v.as_list() for v in part.normals])
            assert np.isfinite(vertices).all() and np.isfinite(planes).all()
            assert np.all(planes[:, :3] @ vertices.T + planes[:, 3, None] < 0.001)
        for i in range(1, 4): assert getattr(body.inertia, f"m_{i}{i}") > 0
        names = {n.name for n in nodes if isinstance(n, N.NiAVObject)}
        assert {b"Bip01", b"Base", b"RotControl", b"BoatPropeller", b"BoatRudder"} <= names
        assert b"BoatDeckStand" in names
        #BoatRuntime overwrites BoatHelm's rotation, the column carries the axle frame and the wheel turns under it
        helm = next(n for n in nodes if getattr(n, "name", None) == b"BoatHelm")
        assert {child.name for child in helm.children} == {b"BoatHelmWheel", b"BoatHelmSpoke", b"BoatHelmHub"}
        assert helm.rotation.as_list() == [[1, 0, 0], [0, 1, 0], [0, 0, 1]]
        column = next(n for n in nodes if getattr(n, "name", None) == b"BoatHelmColumn")
        assert helm in column.children and np.allclose(column.rotation.as_list()[2], (-1, 0, 0))
        for side in (b"L", b"R"):
            assert {prefix + side for prefix in (b"BoatBowLamp", b"Headlight", b"HeadlightCone", b"HeadlampGlow", b"HeadlampDead")} <= names
            anchor = next(n for n in nodes if getattr(n, "name", None) == b"Headlight" + side)
            assert anchor.get_transform(root).get_translation().z > 150
        bounds = np.array(struct.unpack("<6h", sub["OBND"])).reshape(2, 3)
        triangles = 0
        deck_top = None
        original_floor = []
        shader_owners = {}
        for node in nodes:
            if isinstance(node, N.NiAVObject):
                assert not node.controller
                assert np.linalg.det(np.array(node.rotation.as_list())) > 0.99
            if isinstance(node, N.NiTriBasedGeom):
                for shader in (p for p in node.properties if isinstance(p, (N.BSShaderPPLightingProperty, N.BSShaderNoLightingProperty))):
                    assert id(shader) not in shader_owners, f"shared render-pass cache: {shader_owners.get(id(shader))} / {node.name}"
                    shader_owners[id(shader)] = node.name
                transform = node.get_transform(root)
                points = np.array([[v.x, v.y, v.z] for v in (p * transform for p in node.data.vertices)])
                assert np.isfinite(points).all()
                if node.name in (b"HeadlightConeL", b"HeadlightConeR"):
                    assert node.flags & 1 and points[:, 0].min() > 226
                    assert points[:, 0].max() < 960 and points[:, 2].min() > 68
                    shader = next(p for p in node.properties if isinstance(p, N.BSShaderNoLightingProperty))
                    assert shader.shader_flags.sf_z_buffer_test and not shader.shader_flags_2.sf_2_z_buffer_write
                else:
                    assert (points >= bounds[0] - 0.1).all() and (points <= bounds[1] + 0.1).all()
                normals = np.array([[n.x, n.y, n.z] for n in node.data.normals])
                assert np.isfinite(normals).all() and np.allclose(np.linalg.norm(normals, axis=1), 1, atol=0.015)
                faces = list(node.data.get_triangles())
                assert all(0 <= i < len(points) for face in faces for i in face)
                triangles += len(faces)
                if node.name.startswith(b"Boat") and node.name not in (b"BoatChassis01", b"Boat02a:0", b"Boat02a:1"):
                    assert not any(isinstance(p, N.NiAlphaProperty) for p in node.properties), node.name
                    shader = next(p for p in node.properties if isinstance(p, N.BSShaderPPLightingProperty))
                    assert shader.shader_flags.sf_z_buffer_test and shader.shader_flags_2.sf_2_z_buffer_write
                upward = []
                for face in faces:
                    p = points[list(face)]
                    normal = np.cross(p[1] - p[0], p[2] - p[0])
                    if normal[2] > 0.5 * np.linalg.norm(normal):
                        upward.extend(p)
                        if node.name == b"Boat02a:0" and p[:, 2].max() < 90:
                            original_floor.extend(p[:, :2])
                if node.name == b"BoatCockpitDeck": deck_top = np.array(upward)
            if isinstance(node, N.BSShaderTextureSet):
                for texture in node.textures:
                    if not texture: continue
                    name = texture.decode().lower().replace("/", "\\")
                    assert (ROOT / "mod" / name.replace("\\", "/")).is_file() or any(name in bsa.files for bsa in textures), name
            if isinstance(node, N.NiSourceTexture) and node.use_external:
                name = node.file_name.decode().lower().replace("/", "\\")
                assert (ROOT / "mod" / name.replace("\\", "/")).is_file() or any(name in bsa.files for bsa in textures), name
        assert deck_top is not None and len(deck_top) > 3
        angle = math.radians(12)
        clearance = deck_top[:, 2] * math.cos(angle) - np.linalg.norm(deck_top[:, :2], axis=1) * math.sin(angle) - 68
        assert clearance.min() >= 14, f"deck can flood at twelve degrees of combined tilt: {clearance.min()}"
        outline = ConvexHull(deck_top[:, :2])
        for p in original_floor:
            assert np.all(outline.equations[:, :2] @ p + outline.equations[:, 2] < 0.5), "uncovered original floor"
        print("opaque interior PASS: covers donor floor; clearance at 12 degrees", round(float(clearance.min()), 2))
        parts = list(body.shape.sub_shapes)
        def vertical_interval(part, xy, radius=0):
            planes = np.array([p.as_list() for p in part.normals])
            planes[:, 3] = planes[:, 3] * 7 - radius - part.radius * 7
            low, high = -math.inf, math.inf
            for nx, ny, nz, d in planes:
                distance = nx * xy[0] + ny * xy[1] + d
                if abs(nz) < 1e-6:
                    if distance > 0: return None
                elif nz > 0: high = min(high, -distance / nz)
                else: low = max(low, -distance / nz)
            return (low, high) if low <= high else None
        stands = []
        for name in [b"BoatDeckStand"] + [f"BoatPassengerExit{i}".encode() for i in range(1, 4)]:
            stand_node = next(n for n in nodes if getattr(n, "name", None) == name)
            stand = np.array(stand_node.get_transform(root).get_translation().as_list())
            support = [interval[1] for part in parts if (interval := vertical_interval(part, stand[:2]))]
            assert support and 1 <= stand[2] - max(support) <= 4, (name, "deck exit has no matching solid floor")
            #conservative capsule envelope: 20-unit radius and 128-unit standing height
            for part in parts:
                interval = vertical_interval(part, stand[:2], 20)
                assert not interval or interval[1] < stand[2] + 20 or interval[0] > stand[2] + 108, (name, "blocked deck exit")
            assert all(np.linalg.norm(stand[:2] - prior[:2]) >= 45 for prior in stands), "overlapping deck exits"
            stands.append(stand)
            print(name.decode(), "PASS: solid floor and clear standing capsule", stand.tolist())
        print(path.name, "PASS", triangles, "triangles", len(parts), "convex collision parts")
    ref = next(r for r in records.values() if r.get("editor_id") == "DrvCottonwoodBoatREF")
    sub = {s["type"]: value_bytes(s) for s in ref["subrecords"]}
    assert struct.unpack("<I", sub["NAME"])[0] == ids[0]
    assert int(ref["flags"], 16) == 0x400
    assert not set(sub) & {"XOWN", "SCRI"}
    assert struct.unpack("<II", sub["XESP"]) == (0x01000C59, 0)
    pose = struct.unpack("<6f", sub["DATA"])
    assert math.floor(pose[0] / 4096) == 16 and math.floor(pose[1] / 4096) == -23
    report = json.loads((ROOT / "mod/meshes/drivables/boat02/build_report.json").read_text())
    assert pose[2] + report["waterline"] == -2300
    assert report["cockpit_deck"] >= report["waterline"] + 10
    #a runtime capture holds nonaccum at 65.5..66.2, not the kf's 36.85
    assert c.getfloat("fDriverSeatZ") + 4.27 + 65.5 - 36.8494 >= report["cockpit_deck"]
    assert 8 <= c.getfloat("fDriverSeatZ") + 65.5 - report["seat_cushion"][2] <= 12
    print("Cottonwood placement PASS: preference-controlled, persistent and unowned, correct cell and waterline")
    return records


if __name__ == "__main__": check()
