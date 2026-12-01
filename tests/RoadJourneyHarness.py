#!/usr/bin/env python3
import sys
import unittest
from pathlib import Path
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
from road_network.corridor import Support, Clearance, boundaries, generate, smooth
from road_network.stops import StopPlanner
from build_road_journey import rows


def rectangle(x0, x1, y0, y1, z=0):
    return np.array([[[x0,y0,z],[x1,y0,z],[x1,y1,z]], [[x0,y0,z],[x1,y1,z],[x0,y1,z]]], dtype=float)


def mesh(triangles):
    portals = triangles[:, [[0,1],[1,2],[2,0]]]
    sides = np.full((len(triangles),3), -1, dtype=np.int16)
    for i in range(len(triangles)):
        for j in range(i):
            for a in range(3):
                for b in range(3):
                    if np.array_equal(portals[i,a],portals[j,b][::-1]):
                        sides[i,a],sides[j,b] = j,i
    return dict(triangles=triangles,portals=portals,sides=sides,flags=np.zeros(len(triangles),dtype=int),external=[])


def ground(triangles):
    return dict(meshes={'optional-world.esm:000800':mesh(triangles)},
                tiles={(x,y):dict(heights=np.zeros((33,33)),paint=[]) for x in (-1,0) for y in (-1,0)},
                textures={},texture_sets={})


class RoadJourneys(unittest.TestCase):
    def test_support_uses_ground_not_floating_pathing_vertices(self):
        g=ground(rectangle(-500,500,-500,500,180))
        support=Support(g,rectangle(-500,500,-500,500,3))
        np.testing.assert_allclose(support.height(np.array([[0.,0,180],[400,0,180]])),[3,3])

    def test_lower_lane_does_not_snap_to_an_upper_bridge(self):
        support=Support(ground(rectangle(-500,500,-500,500)),rectangle(-500,500,-500,500,128))
        np.testing.assert_allclose(support.height(np.array([[0.,0,8],[0,0,136]])),[0,128])

    def test_a_vertical_textured_wall_is_not_support(self):
        wall=np.array([[[0,-100,0],[0,100,0],[0,0,300]]],float)
        self.assertEqual(Support(ground(rectangle(-500,500,-500,500)),wall).height(np.array([[0.,0,20]]))[0],0)

    def test_native_portal_requires_reciprocal_connection(self):
        g=ground(rectangle(-500,500,-500,500))
        edges,evidence=boundaries(g,np.array([-600,-600]),np.array([600,600]))
        self.assertEqual(len(edges),4)
        g['meshes']['optional-world.esm:000800']['sides'][1,0]=-1
        edges,evidence=boundaries(g,np.array([-600,-600]),np.array([600,600]))
        self.assertEqual(len(edges),6)
        self.assertEqual(evidence['rejected_links'],1)

    def test_bad_external_index_cannot_become_local_connection(self):
        g=ground(rectangle(-500,500,-500,500));m=g['meshes']['optional-world.esm:000800']
        m['flags'][0] |= 4
        edges,evidence=boundaries(g,np.array([-600,-600]),np.array([600,600]))
        self.assertEqual(len(edges),6)

    def test_boundary_distance_measures_segment_not_its_endpoints(self):
        clearance=Clearance(np.array([[[-2000.,0,0],[2000,0,0]]]))
        self.assertEqual(clearance.distance(np.array([[0.,80,0]]))[0],80)

    def test_an_unlinked_fence_cannot_be_crossed(self):
        nav=np.concatenate((rectangle(-2500,0,-1000,1000),rectangle(0,2500,-1000,1000)))
        g=ground(nav);m=g['meshes']['optional-world.esm:000800']
        for i in range(2):
            m['sides'][i,m['sides'][i]>=2]=-1
        for i in range(2,4):
            m['sides'][i,(m['sides'][i]>=0)&(m['sides'][i]<2)]=-1
        with self.assertRaisesRegex(ValueError,'continuous road corridor'):
            generate(g,rectangle(-2500,2500,-600,600),np.empty((0,3,3)),np.array([-1500.,0,20]),np.array([1500.,0,20]),margin=1200)

    def test_road_trip_in_an_optional_world_turns_at_both_ends(self):
        nav=rectangle(-3000,3000,-1400,1400);road=rectangle(-3000,3000,-1000,1000);g=ground(nav)
        c=generate(g,road,np.empty((0,3,3)),np.array([-1500.,0,20]),np.array([1500.,0,20]),margin=1500)
        line,_,_=smooth(c)
        routes,activities,_=StopPlanner(c,Support(g,road)).routes(line)
        for i in range(2):
            data=rows(routes[i],c)
            self.assertTrue(np.isfinite(data).all())
            np.testing.assert_allclose(routes[i][-1],routes[1-i][0])
            incoming=routes[i][-1,:2]-routes[i][-2,:2]
            leaving=routes[1-i][1,:2]-routes[1-i][0,:2]
            self.assertGreater(np.dot(incoming,leaving)/(np.linalg.norm(incoming)*np.linalg.norm(leaving)),.9)
            self.assertGreater(np.linalg.norm(activities[i]-routes[i][0]),150)

    def test_large_gap_does_not_create_a_desert_shortcut(self):
        nav=rectangle(-3000,3000,-1400,1400);road=np.concatenate((rectangle(-3000,-1300,-600,600),rectangle(1300,3000,-600,600)))
        with self.assertRaisesRegex(ValueError,'continuous road corridor'):
            generate(ground(nav),road,np.empty((0,3,3)),np.array([-2000.,0,20]),np.array([2000.,0,20]),margin=1200)


if __name__=='__main__':unittest.main()
