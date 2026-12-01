#!/usr/bin/env python3
"""The patrol roads' clearance rule: the room a course keeps from walls follows the widest class a road admits, walls
between the bake's stations reach the columns, the runtime lanes place each class's body, and the repair mode re-bakes
only the stretches that break the rule, every other line kept byte for byte."""
import argparse
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import build_patrol_roads as patrol
from road_network import centreline, lanes


def quad(a, b, c, d):
    return np.array([[a, b, c], [a, c, d]], float)


def block(x0, x1, y0, y1, top=100.0):
    """the four upright faces of a box standing on z 0"""
    return np.concatenate((quad([x0, y0, 0], [x1, y0, 0], [x1, y0, top], [x0, y0, top]), quad([x1, y0, 0], [x1, y1, 0], [x1, y1, top], [x1, y0, top]),
                           quad([x1, y1, 0], [x0, y1, 0], [x0, y1, top], [x1, y1, top]), quad([x0, y1, 0], [x0, y0, 0], [x0, y0, top], [x0, y1, top])))


def straight(length=6000.0, step=100.0, left=400.0, right=400.0, paved=300.0):
    """a 10 column road file's lines up +y"""
    lines = [f'# Test; {patrol.kSource}; {patrol.kColumns}']
    for y in np.arange(0, length + 1, step):
        lines.append(patrol.kRowFormat % (0, y, 0, left, right, 80.0, patrol.kRoadSpeed, 1, paved, paved))
    return lines + ['']


ACCESS = """[falloutnv_esm-0DA726/test]
sExcludedClasses=truck

[falloutnv_esm-0DA726/narrow]
sAllowedClasses=horse,motorcycle
"""


class Clearance(unittest.TestCase):
    def test_course_room_follows_the_widest_admitted_class(self):
        with tempfile.TemporaryDirectory() as folder:
            output = Path(folder)
            (output / 'access.ini').write_text(ACCESS)
            self.assertEqual([c for c, _ in patrol.admitted(output, 'falloutnv_esm-0DA726', 'test')], ['motorcycle', 'horse', 'car'])
            self.assertEqual(patrol.clearance(output, 'falloutnv_esm-0DA726', 'narrow'), patrol.kClassHalfWidth['horse'])
            self.assertEqual(patrol.clearance(output, 'falloutnv_esm-0DA726', 'open'), patrol.kClassHalfWidth['truck'])
        self.assertAlmostEqual(patrol.course_room(87.4), 87.4 + patrol.kLaneMargin + patrol.kEdgeMargin)
        self.assertGreater(patrol.course_room(patrol.kClassHalfWidth['car']), patrol.course_room(patrol.kClassHalfWidth['horse']))

    def test_a_patrol_course_keeps_its_class_room_from_walls_and_a_journey_keeps_its_own(self):
        import inspect
        from road_network.corridor import generate, kStaticRoom
        self.assertEqual(inspect.signature(generate).parameters['static_room'].default, kStaticRoom)
        seen = []

        def leg(*args, **kwargs):
            seen.append((args[5], kwargs.get('static_room')))
            raise ValueError('stop')
        original = patrol.leg
        patrol.leg = leg
        try:
            for half in (patrol.kClassHalfWidth['car'], patrol.kClassHalfWidth['horse']):
                with self.assertRaises(ValueError):
                    patrol.road(None, None, None, None, None, ['a', 'b'], half, walls=np.zeros((0, 3, 3)), floors=np.zeros((0, 3, 3)))
        finally:
            patrol.leg = original
        self.assertEqual(seen, [(patrol.course_room(h), patrol.course_room(h) + centreline.kRowReach) for h in (patrol.kClassHalfWidth['car'], patrol.kClassHalfWidth['horse'])])

    def test_a_post_between_the_bake_stations_reaches_the_columns(self):
        route = np.array([[0., 0., 0.], [0., 64., 0.], [0., 128., 0.]])
        post = block(145, 155, 27, 37, 300)
        edges = np.zeros((0, 2, 3))
        room = centreline.node_room(route, edges, walls=post, floors=np.zeros((0, 3, 3)))
        #both nodes of the segment it stands beside carry it, so the reach read anywhere between them never passes it
        self.assertTrue(np.allclose(room[:, 1], [145, 145, centreline.kRayReach]))
        self.assertTrue(np.all(room[:, 0] == centreline.kRayReach))
        coarse = centreline.kWallStation
        centreline.kWallStation = 32.0
        try:
            self.assertEqual(centreline.node_room(route, edges, walls=post, floors=np.zeros((0, 3, 3)))[0, 1], centreline.kRayReach)
        finally:
            centreline.kWallStation = coarse

    def test_lanes_place_each_body_as_the_runtime_keeps_right(self):
        classes = [('motorcycle', 37.3), ('horse', 62.5), ('car', 87.4)]
        with tempfile.TemporaryDirectory() as cache:
            placed = lanes.placed('\n'.join(straight()).encode(), 87.4, classes, cache)
            narrow = lanes.placed('\n'.join(straight(right=150, paved=150)).encode(), 87.4, classes, cache)
        middle = lambda lane: lane[len(lane) // 2]
        #wheeled bodies keep the middle of a 300 half, a horse 3/8 of it, the reverse way on the left
        self.assertAlmostEqual(middle(placed['car', 0])[5], 150, places=2)
        self.assertAlmostEqual(middle(placed['car', 1])[5], -150, places=2)
        self.assertAlmostEqual(middle(placed['horse', 0])[5], 112.5, places=2)
        self.assertAlmostEqual(middle(placed['motorcycle', 0])[5], 150, places=2)
        #a half narrower than two car bodies: the car hugs its kerb, over the centre by what it must
        self.assertAlmostEqual(middle(narrow['car', 0])[5], 150 - 15 - 87.4, places=2)
        lane = placed['car', 0]
        wall = block(240, 260, 2900, 3100)
        room = lanes.body_room(lane, 87.4, wall, np.zeros((0, 3, 3)))
        at = np.argmin(np.abs(lane[:, 0] - 3000))
        self.assertAlmostEqual(room[at], 240 - 150 - 87.4, delta=.01)
        self.assertGreater(room[np.argmin(np.abs(lane[:, 0] - 1000))], 400)

    def test_a_re_baked_course_eases_into_the_written_line_at_its_anchors(self):
        old = np.column_stack((np.zeros(21), np.arange(0, 2001, 100.), np.zeros(21)))
        new = old + [60, 0, 0]
        new[[0, -1], 0] = 0

        class Off:
            def snap(self, points):
                return points, np.zeros(len(points), dtype=bool)
        mixed = patrol.eased(old, new, Off())
        self.assertTrue(np.allclose(mixed[[0, -1]], old[[0, -1]]))
        self.assertTrue(np.allclose(mixed[5:16, 0], 60, atol=.5))
        step = np.abs(np.diff(mixed[:, 0])) / np.diff(mixed[:, 1])
        self.assertLess(step.max(), .35)

    def test_repair_re_bakes_only_the_stretches_breaking_the_rule(self):
        #a kerb the written right column never saw comes within kBodyRoom of the car's body, the centre line keeping its room,
        #and a post the centre line passes nearer than a car's course room but a horse's
        kerb = block(240, 280, 2803.7, 3197.1)
        post = block(-110, -100, 5003.3, 5011.9)
        walls = np.concatenate((kerb, post))
        road = np.array([[x, y, 0.] for x in np.arange(-300, 301, 32) for y in np.arange(-500, 6501, 32)])

        class Stub(patrol.Repair):
            def __init__(self, args, paths):
                self.args, self.walls, self.floors = args, walls, np.zeros((0, 3, 3))

            def local(self, window):
                return dict(boundaries=np.zeros((0, 2, 3)), cut=np.zeros(0, dtype=bool), road=road)

            def course(self, data, first, last, half):
                return None
        with tempfile.TemporaryDirectory() as folder:
            output = Path(folder)
            world = output / 'falloutnv_esm-0DA726'
            world.mkdir()
            (output / 'access.ini').write_text(ACCESS)
            lines = straight()
            path = world / 'test.txt'
            path.write_bytes('\n'.join(lines).encode('ascii'))
            other = world / 'other.txt'
            other.write_bytes('\n'.join(straight(length=500)).encode('ascii'))
            index = [dict(name='other', nodes=6, length=30259.625162889555, sha256='x'), dict(name='test', nodes=61, length=6000.0, sha256='y')]
            (output / 'patrols.json').write_text(json.dumps(index, indent=2) + '\n')
            before = (output / 'patrols.json').read_text().splitlines()
            original = patrol.Repair
            patrol.Repair = Stub
            try:
                patrol.repair(argparse.Namespace(world='FalloutNV.esm:0DA726', only='test', output=output, cache=output / 'cache', report=output / 'report.json'))
            finally:
                patrol.Repair = original
            report = json.loads((output / 'report.json').read_text())
            after = path.read_bytes().decode('ascii').split('\n')
            after_index = (output / 'patrols.json').read_text().splitlines()
        self.assertEqual([r['kind'] for r in report], ['columns', 'columns'])
        post_stretch, kerb_stretch = report
        self.assertEqual(kerb_stretch['level'], 'car')
        self.assertNotIn('gap', kerb_stretch)
        self.assertLess(kerb_stretch['before']['car/0'], patrol.kBodyRoom)
        self.assertGreaterEqual(kerb_stretch['after']['car/0'], patrol.kBodyRoom)
        #the post leaves no course for a car, the line is kept where horses and bikes are served and the car's gap is told
        self.assertEqual(post_stretch['level'], 'horse')
        self.assertAlmostEqual(post_stretch['gap']['centre'], patrol.course_room(87.4) - 100, delta=1)
        self.assertEqual(len(after), len(lines))
        changed = [i for i, (a, b) in enumerate(zip(lines, after)) if a != b]
        #node k stands on line k + 1 at along 100 k, the anchors' own lines are kept
        inside = set()
        for stretch in report:
            first, last = (round(v / 100) for v in stretch['anchors'])
            inside |= set(range(first + 2, last + 1))
        self.assertTrue(changed and set(changed) <= inside)
        for i in changed:
            old, new = lines[i].split(' '), after[i].split(' ')
            self.assertEqual(len(new), 10)
            self.assertEqual(old[:3] + old[5:8], new[:3] + new[5:8])
        self.assertEqual([a == b for a, b in zip(before, after_index)].count(False), 1)
        entry = json.loads('\n'.join(after_index))[1]
        self.assertEqual(entry['sha256'], hashlib.sha256('\n'.join(after).encode('ascii')).hexdigest())


if __name__ == '__main__':
    unittest.main()
