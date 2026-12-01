#!/usr/bin/env python3
import math
import io
from pathlib import Path
import struct
import sys
import tempfile
import unittest

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from road_network.geometry import N, deduplicate, placed, raster, road_texture, surface_triangles
from road_network.network import connect, example
from road_network.sources import identity, read_profile
from audit_road_network_gaps import audit


def rectangle(x0, x1, y0, y1, z):
    return np.array([[[x0, y0, z], [x1, y0, z], [x1, y1, z]],
                     [[x0, y0, z], [x1, y1, z], [x0, y1, z]]], dtype=float)


def sub(name, body):
    return name.encode() + struct.pack("<H", len(body)) + body


def record(kind, fid, body, flags=0):
    return kind.encode() + struct.pack("<IIIIHH", len(body), flags, fid, 0, 0, 0) + body


def group(label, kind, body):
    return b"GRUP" + struct.pack("<I", 24+len(body)) + struct.pack("<IiII", label, kind, 0, 0) + body


class RoadNetworkTests(unittest.TestCase):
    def gap_audit(self, triangles):
        points, graph, labels, _ = self.graph(triangles)
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "graph.npz"
            np.savez(path, points=points, labels=labels, indptr=graph.indptr)
            return audit(path, minimum=10)

    def test_gap_audit_locates_a_short_missing_section(self):
        result = self.gap_audit(np.concatenate((rectangle(-512, -128, -128, 128, 0),
                                               rectangle(64, 512, -128, 128, 0))))
        self.assertEqual(len(result["candidates"]), 1)
        self.assertEqual(result["candidates"][0]["length_units"], 192)

    def test_gap_audit_excludes_other_decks_and_small_patches(self):
        for second in (rectangle(-128, 128, -512, 512, 512), rectangle(128, 192, 0, 64, 0)):
            result = self.gap_audit(np.concatenate((rectangle(-512, -128, -128, 128, 0), second)))
            self.assertEqual(result["candidates"], [])

    def test_road_words_on_signs_and_lamps_are_not_road_surfaces(self):
        for texture in ("textures/urban/streetlight01.dds", "textures/long15/highway_sign.dds", "textures/clutter/oasistreetrunk.dds"):
            self.assertFalse(road_texture(texture, ["road", "street", "highway"]))
        self.assertTrue(road_texture("textures/unfamiliar/roads/paving.dds", ["road", "street", "highway"]))

    def test_renamed_mesh_uses_surface_texture_and_applies_root_once(self):
        def nif(root_shape):
            data = N.Data(version=0x14020007, user_version=11, user_version_2=34)
            data.header.endian_type = 1
            shape, geom = N.NiTriShape(), N.NiTriShapeData()
            shape.name, shape.data = b"UnrelatedName", geom
            shape.translation.x = 20
            geom.num_vertices, geom.has_vertices = 3, True
            geom.vertices.update_size()
            for v, xyz in zip(geom.vertices, [(0, 0, 0), (128, 0, 0), (0, 128, 0)]):
                v.x, v.y, v.z = xyz
            geom.set_triangles([(0, 1, 2)])
            shader, textures = N.BSShaderPPLightingProperty(), N.BSShaderTextureSet()
            textures.num_textures = 6
            textures.textures.update_size()
            textures.textures[0] = b"textures/custom/roads/paving.dds"
            shader.texture_set = textures
            shape.add_property(shader)
            root = shape if root_shape else N.NiNode()
            if not root_shape:
                root.translation.x = 100
                root.add_child(shape)
            data.roots = [root]
            stream = io.BytesIO()
            data.write(stream)
            return stream.getvalue()
        for root_shape, expected in ((True, 20), (False, 120)):
            triangles, textures = surface_triangles(nif(root_shape), ["road"])
            self.assertEqual(triangles.shape, (1, 3, 3))
            self.assertEqual(triangles[0, 0, 0], expected)

    def graph(self, triangles):
        points = deduplicate(raster(triangles, 64), 64)
        return points, *connect(points, 64)

    def test_crossing_decks_do_not_make_a_junction(self):
        triangles = np.concatenate((rectangle(-512, 512, -128, 128, 0), rectangle(-128, 128, -512, 512, 512)))
        points, graph, labels, width = self.graph(triangles)
        self.assertEqual(len(np.unique(labels)), 2)
        route = example(graph, points, labels, width)
        self.assertGreater(len(route), 10)
        self.assertEqual(np.ptp(points[route, 2]), 0)

    def test_a_missing_road_section_is_not_a_shortcut(self):
        triangles = np.concatenate((rectangle(-512, -128, -128, 128, 0), rectangle(128, 512, -128, 128, 0)))
        _, _, labels, _ = self.graph(triangles)
        self.assertEqual(len(np.unique(labels)), 2)

    def test_abutting_meshes_make_one_road(self):
        triangles = np.concatenate((rectangle(-512, 0, -128, 128, 0), rectangle(0, 512, -128, 128, 0)))
        points, graph, labels, width = self.graph(triangles)
        self.assertEqual(len(np.unique(labels)), 1)
        self.assertEqual(len(points), len(np.unique(points, axis=0)))
        route = example(graph, points, labels, width)
        self.assertGreater(np.ptp(points[route, 0]), 900)

    def test_a_bank_of_kerb_high_steps_is_a_kerb_only_on_a_slab(self):
        #a 30 degree bank sampled at 32 units, each step under the 40 unit kerb and over the slope limit
        points = np.array([[0., y, max(0., y - 64) * .58] for y in np.arange(0, 320, 32)])
        _, labels, _ = connect(points, 32, 40)
        self.assertEqual(len(np.unique(labels)), 1)
        _, labels, _ = connect(points, 32, 40, np.zeros(len(points), dtype=bool))
        self.assertGreater(len(np.unique(labels)), 1)
        edge = np.zeros(len(points), dtype=bool)
        edge[3] = True
        steps = np.array([[0., y, 18. if y >= 96 else 0.] for y in np.arange(0, 320, 32)])
        _, labels, _ = connect(steps, 32, 40, edge)
        self.assertEqual(len(np.unique(labels)), 1)

    def test_slope_and_wrong_facing_surfaces_are_rejected(self):
        triangles = rectangle(-512, 512, -128, 128, 0)
        triangles[:, :, 2] = triangles[:, :, 0] * 2
        self.assertEqual(len(raster(triangles, 64)), 0)
        self.assertEqual(len(raster(rectangle(-512, 512, -128, 128, 0)[:, ::-1], 64)), 0)

    def test_a_placed_static_takes_its_outline_out_of_the_road(self):
        from road_network.corridor import kStaticRoom, obstructed
        from road_network.statics import footprints, kStep
        wreck = np.array([[0., 0., 10.], [200., 0., 10.], [200., 100., 10.], [0., 100., 10.]])
        points = np.array([[100., 50., 10.], [100., -30., 10.], [100., -200., 10.], [100., 50., 400.]])
        room = obstructed(points, [wreck])
        self.assertEqual(room[0], 0)
        self.assertAlmostEqual(room[1], 30, places=3)
        self.assertLess(room[1], kStaticRoom)
        self.assertAlmostEqual(room[2], 200, places=3)
        self.assertEqual(room[3], 512)
        self.assertTrue(np.all(obstructed(points, []) == 512))
        #a box read from bounds stands where its reference stands and turns with it, only where it reaches into the band over the ground
        statics = dict(pose=np.array([[1000., 2000., 50., 0., 0., math.pi / 2], [5000., 0., 50., 0., 0., 0.]]), scale=np.array([1., 1.]),
                       radius=np.array([120., 120.]), obnd=np.array([[-100., -50., 0., 100., 50., 80.], [-100., -50., 0., 100., 50., kStep - 5]]),
                       solid=np.array([True, True]), base=['a', 'b'])
        db = dict(bases=dict(a=dict(model='wreck.nif'), b=dict(model='kerb.nif')))
        outlines = footprints(db, None, statics, lambda at: np.full(len(at), 50.), np.array([-1.0e5, -1.0e5]), np.array([1.0e5, 1.0e5]),
                              {'wreck.nif': None, 'kerb.nif': None})
        self.assertEqual(len(outlines), 1)
        span = outlines[0][:, :2].max(0) - outlines[0][:, :2].min(0)
        self.assertTrue(np.allclose(span, [100, 200], atol=.01))
        self.assertTrue(np.allclose(outlines[0][:, :2].mean(0), [1000, 2000], atol=.01))
        self.assertTrue(np.all(outlines[0][:, 2] == 50))

    def test_a_static_the_runtime_does_not_read_bounds_the_road_by_its_collision(self):
        from road_network.corridor import obstructed, stand_on, wall_rays
        from road_network.statics import Obstacles, footprints, kLargest, walls

        def quad(a, b, c, d):
            return np.array([[a, b, c], [a, c, d]], float)
        #a slab 35 over the navmesh longer than kLargest: ridden up a ramp at its west end, fenced by its south side, its
        #east end broken off at 45 degrees. apart from it a 20 degree slope the navmesh lies on
        end = kLargest + 400
        slab = np.concatenate((quad([0, 0, 35], [end, 0, 35], [end, 400, 35], [0, 400, 35]),
                               quad([-200, 0, 0], [0, 0, 35], [0, 400, 35], [-200, 400, 0]),
                               quad([0, 0, 0], [end, 0, 0], [end, 0, 35], [0, 0, 35]),
                               quad([end, 0, 35], [end + 35, 0, 0], [end + 35, 400, 0], [end, 400, 35])))
        slope = quad([3000, 0, 0], [4000, 0, 364], [4000, 400, 364], [3000, 400, 0])
        statics = dict(pose=np.zeros((2, 6)), scale=np.ones(2), radius=np.full(2, 2000.), obnd=np.zeros((2, 6)), solid=np.array([True, True]),
                       read=np.array([False, False]), base=['s', 'r'], bounds=[[], []])
        db = dict(bases=dict(s=dict(model='slab.nif'), r=dict(model='slope.nif')))
        models = {('faces', 'slab.nif'): slab, ('faces', 'slope.nif'): slope}
        ground = dict(tiles={}, meshes={'a': dict(triangles=np.concatenate((quad([-9e3, -9e3, 0], [9e3, -9e3, 0], [9e3, 9e3, 0], [-9e3, 9e3, 0]), slope)))})
        box = np.array([-1e5, -1e5]), np.array([1e5, 1e5])
        found = footprints(db, None, statics, lambda at: np.zeros(len(at)), *box, models, ground=ground)
        self.assertIsInstance(found, Obstacles)
        self.assertEqual(len(found), 0)
        read = walls(db, None, statics, ground, *box, models)
        self.assertEqual((len(found.walls), len(found.floors)), (len(read[0]), len(read[1])))
        #over the slab from the navmesh under it, beside its fenced side, on its top, past its broken end, on its ramp, on the slope
        points = np.array([[500., 200., 0.], [500., -50., 0.], [500., 200., 35.], [end + 100, 200., 0.], [-100., 200., 17.5], [3500., 200., 182.]])
        self.assertTrue(np.allclose(stand_on(points, found.floors), [35, 0, 35, 0, 17.5, 182]))
        room = obstructed(points, found)
        self.assertEqual(room[0], 512)
        self.assertAlmostEqual(room[1], 50, places=3)
        self.assertEqual(room[2], 512)
        self.assertAlmostEqual(room[3], 90, places=3)
        self.assertEqual(room[4], 512)
        self.assertEqual(room[5], 512)
        self.assertTrue(np.all(obstructed(points, found, stand=np.full(len(points), 1000.)) == 512))
        reach, _ = wall_rays(points[[1]], np.array([[0., 1.]]), found.walls, 1000., found.floors)
        self.assertTrue(np.allclose(reach, [[1000, 50]]))

    def test_native_yaw_and_scale(self):
        result = placed(np.array([[[100., 0, 0]]]), [10, 20, 30, 0, 0, math.pi/2], 2)
        np.testing.assert_allclose(result[0, 0], [10, -180, 30], atol=1e-8)

    def test_native_combined_rotation_order(self):
        result = placed(np.array([[[0., 0, 1]]]), [0, 0, 0, math.pi/2, math.pi/2, 0], 1)
        np.testing.assert_allclose(result[0, 0], [-1, 0, 0], atol=1e-8)

    def test_master_identity_is_independent_of_runtime_load_index(self):
        self.assertEqual(identity("Custom.esm", ["FalloutNV.esm", "LonesomeRoad.esm"], 0x02000800), "custom.esm:000800")
        self.assertEqual(identity("Patch.esp", ["Custom.esm"], 0x00000800), "custom.esm:000800")
        with self.assertRaises(ValueError):
            identity("Custom.esm", [], 0x04000800)

    def test_profile_override_moves_then_deletes_reference(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            data = root / "Data"
            profile = root / "profiles" / "Test"
            data.mkdir()
            profile.mkdir(parents=True)
            (profile / "modlist.txt").write_text("")
            (profile / "plugins.txt").write_text("AnyWorld.esm\nPatch.esp\n")
            header = sub("HEDR", struct.pack("<fII", 1.34, 5, 0x900))
            base = record("STAT", 0x802, sub("MODL", b"anything.nif\0"))
            world = record("WRLD", 0x800, sub("EDID", b"UnfamiliarWorld\0"))
            cell = record("CELL", 0x801, sub("XCLC", struct.pack("<ii", 0, 0)))
            def ref(x, flags=0):
                return record("REFR", 0x803, sub("NAME", struct.pack("<I", 0x802)) + sub("DATA", struct.pack("<6f", x, 0, 0, 0, 0, 0)), flags)
            (data / "AnyWorld.esm").write_bytes(record("TES4", 0, header) + base + world + group(0x800, 1, cell + group(0x801, 6, ref(100))))
            patch_header = record("TES4", 0, header + sub("MAST", b"AnyWorld.esm\0") + sub("DATA", bytes(8)))
            (data / "Patch.esp").write_bytes(patch_header + world + group(0x800, 1, cell + group(0x801, 6, ref(500))))
            db, _ = read_profile(data, profile, ROOT.parent / "esp-mcp-server")
            self.assertEqual(len(db["refs"]), 1)
            self.assertEqual(db["refs"]["anyworld.esm:000803"]["pose"][0], 500)
            self.assertEqual(db["refs"]["anyworld.esm:000803"]["world"], "anyworld.esm:000800")
            (data / "Patch.esp").write_bytes(patch_header + record("REFR", 0x803, b"", 0x20))
            db, _ = read_profile(data, profile, ROOT.parent / "esp-mcp-server")
            self.assertTrue(db["refs"]["anyworld.esm:000803"]["flags"] & 0x20)


if __name__ == "__main__":
    unittest.main()
