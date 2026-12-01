"""Editable offline hypotheses; never writes installed horse or rider assets."""
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

import render_hap_horse_rider_composite as composite

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'MorbidMotionsFNV/tools'))
from retarget_to_fnv import _apply_arm_ik_targets, _apply_chain_ik_targets


def evaluated_points(obj):
    evaluated = obj.evaluated_get(bpy.context.evaluated_depsgraph_get())
    mesh = evaluated.to_mesh()
    points = [obj.matrix_world @ vertex.co for vertex in mesh.vertices]
    evaluated.to_mesh_clear()
    return points


def connected_parts(mesh, points):
    parents = list(range(len(points)))
    def root(index):
        while parents[index] != index:
            parents[index] = parents[parents[index]]
            index = parents[index]
        return index
    def join(a, b):
        parents[root(a)] = root(b)
    seen = {}
    for index, point in enumerate(points):
        key = tuple(round(value, 3) for value in point)
        if key in seen:
            join(index, seen[key])
        seen[key] = index
    for face in mesh.polygons:
        for index in face.vertices:
            join(face.vertices[0], index)
    parts = {}
    for index in range(len(points)):
        parts.setdefault(root(index), []).append(index)
    return list(parts.values())


class Supports:
    def __init__(self, horse, saddle, rider, body, shorten=16, widen=5, tread_slope=0, tread_drop=0, ring_widen=0, ring_height_drop=0):
        self.saddle, self.body = saddle, body
        points = evaluated_points(saddle)
        self.treads, self.soles, self.sole_indices = {}, {}, {}
        saddle.shape_key_add(name='Existing tack')
        self.key = saddle.shape_key_add(name='Study: shorter stirrup leathers')
        selected, ring_offsets = [], {}
        for part in connected_parts(saddle.data, points):
            lower = Vector(tuple(min(points[i][axis] for i in part) for axis in range(3)))
            upper = Vector(tuple(max(points[i][axis] for i in part) for axis in range(3)))
            if lower.z < 80 and upper.z < 97 and (lower.x > 15 or upper.x < -15):
                selected.extend(part)
                if lower.z < 54 and upper.z < 67:
                    side = 'L' if upper.x < 0 else 'R'
                    self.treads[side] = [i for i in part if 1 < points[i].z - lower.z < 1.3]
                    centre_y = sum(points[i].y for i in self.treads[side])/len(self.treads[side])
                    centre_x = sum(points[i].x for i in self.treads[side])/len(self.treads[side])
                    for i in part:
                        taper=min(1,(upper.z-points[i].z)/4)
                        height=max(0,(points[i].z-lower.z-1.3)/(upper.z-lower.z-1.3))
                        ring_offsets[i] = Vector(((points[i].x-centre_x)*ring_widen/5,0,(tread_slope*(points[i].y-centre_y)-tread_drop)*taper-ring_height_drop*height))
        if set(self.treads) != {'L', 'R'} or any(len(v) != 6 for v in self.treads.values()):
            raise ValueError('tread geometry changed; inspect the visible saddle before fitting')
        self.original_treads = self.targets()
        for index in selected:
            point = points[index]
            weight = min(1, max(0, (96 - point.z) / (96 - 66)))
            offset = Vector((math.copysign(widen, point.x), 0, shorten)) * weight
            offset += ring_offsets.get(index,Vector())
            if index not in ring_offsets:offset.z-=ring_height_drop*weight
            skin = Matrix(((0, 0, 0), (0, 0, 0), (0, 0, 0)))
            for group in saddle.data.vertices[index].groups:
                bone = horse.pose.bones[saddle.vertex_groups[group.group].name]
                transform = horse.matrix_world @ bone.matrix @ bone.bone.matrix_local.inverted() \
                    @ horse.matrix_world.inverted() @ saddle.matrix_world
                skin += transform.to_3x3() * group.weight
            self.key.data[index].co += skin.inverted() @ offset
        boot_points = evaluated_points(body)
        for side in ('L', 'R'):
            foot = rider.pose.bones[f'Bip01 Foot.{side}']
            toe = composite.bone_point(rider, f'Bip01 Toe0.{side}')
            candidates = []
            for vertex in body.data.vertices:
                weight = sum(g.weight for g in vertex.groups if body.vertex_groups[g.group].name in
                             (f'Bip01 Foot.{side}', f'Bip01 Toe0.{side}'))
                if weight > .7 and toe.y - 5 < boot_points[vertex.index].y < toe.y - 1:
                    candidates.append(vertex.index)
            indices = sorted(candidates, key=lambda i: boot_points[i].z)[:2]
            if len(indices) != 2:
                raise ValueError('cannot identify boot ball underside')
            sole = sum((boot_points[i] for i in indices), Vector()) / len(indices)
            self.soles[side] = (rider.matrix_world @ foot.matrix).inverted() @ sole
            self.sole_indices[side] = indices
        self.description = {'shortening_units': shorten, 'outward_units_per_side': widen, 'tread_slope':tread_slope, 'tread_drop':tread_drop, 'ring_widen':ring_widen, 'changed_vertices': len(selected),
                            'tread_vertices': self.treads, 'sole_vertices': self.sole_indices}

    def targets(self):
        points = evaluated_points(self.saddle)
        return {side: sum((points[i] for i in indices), Vector()) / len(indices)
                for side, indices in self.treads.items()}

    def contact_errors(self):
        targets, points = self.targets(), evaluated_points(self.body)
        return {side: (sum((points[i] for i in indices), Vector()) / len(indices) - targets[side]).length
                for side, indices in self.sole_indices.items()}


def apply_study(rider, supports, gait, saddle_height, mean_height, fold=None, absorption=.15):
    controlled = set(rider.pose.bones.keys())
    world, inverse = rider.matrix_world.copy(), rider.matrix_world.inverted()
    pelvis = composite.bone_point(rider, 'Bip01 Pelvis')
    #absorb some of the measured saddle stroke; no independent procedural oscillator
    shift = Vector((0, 0, -absorption * (saddle_height - mean_height)))
    wrists = {side: rider.pose.bones[f'Bip01 Hand.{side}'].head.copy() for side in ('L', 'R')}
    elbows = {side: rider.pose.bones[f'Bip01 Forearm.{side}'].head.copy() for side in ('L', 'R')}
    lean = math.radians({'Canter': 13, 'Gallop': 3, 'Sprint': 0}[gait] if fold is None else fold)
    turn = Matrix.Rotation(-lean, 4, 'X')
    for name in ('Bip01 Pelvis', 'Bip01 Spine'):
        bone = rider.pose.bones[name]
        matrix = world @ bone.matrix
        if name == 'Bip01 Spine':
            rotation = turn.to_3x3() @ matrix.to_3x3()
            position = pelvis + shift + turn.to_3x3() @ (matrix.translation - pelvis)
            matrix = rotation.to_4x4()
            matrix.translation = position
        else:
            matrix.translation += shift
        bone.matrix = inverse @ matrix
        bpy.context.view_layer.update()
    head = rider.pose.bones['Bip01 Head']
    matrix = world @ head.matrix
    rotation = Matrix.Rotation(lean * .65, 3, 'X') @ matrix.to_3x3()
    corrected = rotation.to_4x4()
    corrected.translation = matrix.translation
    head.matrix = inverse @ corrected
    bpy.context.view_layer.update()
    targets = supports.targets()
    ankles, knees, chains = {}, {}, {}
    for side in ('L', 'R'):
        foot = rider.pose.bones[f'Bip01 Foot.{side}']
        sole_offset = (world @ foot.matrix).to_3x3() @ supports.soles[side]
        ankles[side] = inverse @ (targets[side] - sole_offset)
        hip = composite.bone_point(rider, f'Bip01 Thigh.{side}')
        sign = -1 if side == 'L' else 1
        knees[side] = inverse @ ((hip + targets[side]) * .5 + Vector((sign * 32, 17, 0)))
        chains[side] = tuple(f'Bip01 {bone}.{side}' for bone in ('Thigh', 'Calf', 'Foot'))
    _apply_chain_ik_targets(rider, controlled, chains, ankles, knees)
    _apply_arm_ik_targets(rider, controlled, wrists, elbows)
    return {'pelvis_shift_z': shift.z, 'added_fold_degrees': math.degrees(lean)}
