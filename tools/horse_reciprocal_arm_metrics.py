"""Measure the deformed forearm separately from horse-contact clearance."""
from mathutils import Vector
from mathutils.geometry import convex_hull_2d


def forearm_edges(meshes, side):
    result = []
    for obj in meshes:
        if obj.get('affinity_role') != 'body':
            continue
        groups = {g.index for g in obj.vertex_groups
                  if g.name in ('Bip01 Forearm.'+side, 'Bip01 ForeTwist.'+side)}
        vertices = {v.index for v in obj.data.vertices
                    if sum(g.weight for g in v.groups if g.group in groups) > .5}
        edges = [tuple(e.vertices) for e in obj.data.edges
                 if all(i in vertices for i in e.vertices)]
        if edges:
            result.append((obj.name, edges))
    return result


def forearm_sections(actor, side, edges, vertices):
    elbow = actor.matrix_world @ actor.pose.bones['Bip01 Forearm.'+side].head
    wrist = actor.matrix_world @ actor.pose.bones['Bip01 Hand.'+side].head
    axis = (wrist-elbow).normalized()
    x = axis.orthogonal().normalized()
    y = axis.cross(x)
    areas = []
    for fraction in (.35, .6, .8):
        centre = elbow.lerp(wrist, fraction)
        points = []
        for name, pairs in edges:
            for i, j in pairs:
                a, b = vertices[name][i]-centre, vertices[name][j]-centre
                da, db = a.dot(axis), b.dot(axis)
                if da*db >= 0:
                    continue
                v = a.lerp(b, da/(da-db))
                points.append(Vector((v.dot(x), v.dot(y))))
        if len(points) < 3:
            raise RuntimeError('forearm surface section is missing')
        hull = [points[i] for i in convex_hull_2d(points)]
        areas.append(abs(sum(a.x*b.y-b.x*a.y for a, b in zip(hull,hull[1:]+hull[:1])))*.5)
    return areas


def elbow_outside_shoulder(actor, side):
    centre = actor.pose.bones['Bip01 Spine2'].head.y
    shoulder = actor.pose.bones['Bip01 UpperArm.'+side].head.y
    elbow = actor.pose.bones['Bip01 Forearm.'+side].head.y
    return (elbow-centre)/(shoulder-centre)
