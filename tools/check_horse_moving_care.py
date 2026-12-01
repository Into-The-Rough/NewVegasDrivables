"""Independently sample the saved moving-care scene and its skinned geometry."""
import argparse
import hashlib
import json
import math
import re
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree
from mathutils.kdtree import KDTree

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/horse-moving-care'
EPSILON = .002
LIMITS = {'protected_matrix_and_skin': EPSILON, 'left_wrist': EPSILON,
          'left_hand_skin': .5, 'contact_palm_gap': 2, 'contact_normal_dot': -.35,
          'minimum_visible_hand_excursion': 8}
RIGHT_ARM = {'Bip01 Clavicle.R', 'Bip01 UpperArm.R', 'Bip01 RUpArmTwistBone',
             'Bip01 Forearm.R', 'Bip01 ForeTwist.R', 'Bip01 Hand.R',
             'Bip01 ForeTwistDriver.R'}
RIGHT_ARM.update('Bip01 ' + name + '.R' for name in
                 ('Thumb1', 'Thumb11', 'Thumb12', 'Finger1', 'Finger11', 'Finger12',
                  'Finger2', 'Finger21', 'Finger22', 'Finger3', 'Finger31', 'Finger32',
                  'Finger4', 'Finger41', 'Finger42'))
RIDER_MASK = RIGHT_ARM | {'Bip01 Spine1', 'Bip01 Spine2', 'Bip01 UpperArm.L',
                          'Bip01 Forearm.L', 'Bip01 Hand.L'}
DIRECTIONS = [Vector(v).normalized() for v in
              ((1, .137, .071), (-.211, 1, .093), (.173, .251, 1))]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def geometry(obj):
    evaluated = obj.evaluated_get(bpy.context.evaluated_depsgraph_get())
    mesh = evaluated.to_mesh()
    points = [evaluated.matrix_world @ vertex.co for vertex in mesh.vertices]
    polygons = [tuple(face.vertices) for face in mesh.polygons]
    evaluated.to_mesh_clear()
    return points, polygons


def tree(points, faces):
    return BVHTree.FromPolygons(points, faces, epsilon=0)


def signed_distance(surface, point):
    nearest, normal, _, distance = surface.find_nearest(point)
    if nearest is None:
        raise ValueError('empty collision surface')
    if (point-nearest).dot(normal) >= 0:
        return distance
    inside = 0
    for direction in DIRECTIONS:
        origin, intersections = point.copy(), 0
        for _ in range(128):
            hit, _, _, _ = surface.ray_cast(origin, direction)
            if hit is None:
                break
            intersections += 1
            origin = hit + direction*.0001
        else:
            raise ValueError('containment ray did not escape')
        inside += intersections % 2
    return -distance if inside >= 2 else distance


def collision(surface, points, faces):
    distances = [signed_distance(surface, p) for p in points]
    return {'clearance': min(abs(d) for d in distances),
            'penetration': max(0, -min(distances)),
            'penetrating_vertices': sum(d < -EPSILON for d in distances),
            'triangle_intersections': len(surface.overlap(tree(points, faces))),
            'deepest_vertices': [{'index': i, 'signed_distance': distances[i], 'position': list(points[i])}
                                  for i in sorted(range(len(points)), key=lambda i: distances[i])[:6]]}


def maximum_distance(a, b, indices=None):
    if len(a) != len(b):
        raise ValueError('mesh topology changed between actions')
    selected = indices if indices is not None else range(len(a))
    return max(((a[i]-b[i]).length for i in selected), default=0)


def centroid(points):
    return sum(points, Vector()) / len(points)


def rotation_difference(a, b):
    qa, qb = a.to_quaternion(), b.to_quaternion()
    cosine = abs(qa.dot(qb)) / (qa.magnitude*qb.magnitude)
    return math.degrees(2*math.acos(min(1, cosine)))


def blend_basis(a, b, amount):
    pa, qa, sa = a.decompose()
    pb, qb, sb = b.decompose()
    return Matrix.LocRotScale(pa.lerp(pb, amount), qa.slerp(qb, amount), sa.lerp(sb, amount))


class Review:
    def __init__(self, path, gait='Trot', authoring=None):
        bpy.ops.wm.open_mainfile(filepath=str(path))
        self.scene = bpy.context.scene
        self.rider = bpy.data.objects['Rider']
        self.horse = bpy.data.objects['Horse']
        self.base = bpy.data.actions['MC_Rider_'+gait+'_Base']
        self.care = bpy.data.actions['MC_Rider_'+gait+'_Care']
        self.horse_base = bpy.data.actions.get('MC_Horse_'+gait+'_Base') or bpy.data.actions['MC_Horse_'+gait]
        self.horse_care = bpy.data.actions.get('MC_Horse_'+gait+'_Care') or self.horse_base
        self.armatures = (self.horse, self.rider)
        self.start, self.end = map(float, self.care.frame_range)
        self.fps = self.scene.render.fps / self.scene.render.fps_base
        self.duration = (self.end-self.start)/self.fps
        self.meshes = {o.name: o for o in self.scene.objects if o.type == 'MESH'
                       and o.parent in self.armatures and not o.hide_render}
        for name in ('Horse Body', 'RightHand:0', 'LeftHand:0', 'Saddle', 'Mounted Reins L', 'Mounted Reins R'):
            if name not in self.meshes:
                raise ValueError('missing visible actual mesh: '+name)
        self.changed_horse = {'DrvHorseReinGripR', 'DrvHorseReinGuideR'}
        self.right_world = set(RIGHT_ARM)
        for name in RIGHT_ARM:
            bone = self.rider.data.bones.get(name)
            if bone:
                self.right_world.update(b.name for b in bone.children_recursive)
        self.arm_world = set(self.right_world)
        for name in RIDER_MASK-RIGHT_ARM:
            self.right_world.add(name)
            self.right_world.update(b.name for b in self.rider.data.bones[name].children_recursive)
        self.horse_world = set(self.changed_horse)
        for name in self.changed_horse:
            self.horse_world.update(b.name for b in self.horse.data.bones[name].children_recursive)
        self.stable_vertices = {}
        self.arm_vertices = {}
        for name, obj in self.meshes.items():
            controlled = self.right_world if obj.parent == self.rider else self.horse_world
            stable, moving = [], []
            for vertex in obj.data.vertices:
                affected = any(g.weight > .00001 and obj.vertex_groups[g.group].name in controlled
                               for g in vertex.groups)
                (moving if affected else stable).append(vertex.index)
            self.stable_vertices[name] = stable
            if obj.parent == self.rider and name not in ('RightHand:0', 'LeftHand:0'):
                self.arm_vertices[name] = [v.index for v in obj.data.vertices if any(
                    g.weight > .00001 and obj.vertex_groups[g.group].name in self.arm_world for g in v.groups)]
        self.set_time(0, False)
        self.contact = json.loads((authoring or WORK/'authoring.json').read_text())['contact']
        inverse_hand = (self.rider.matrix_world @ self.rider.pose.bones['Bip01 Hand.R'].matrix).inverted()
        hand_points, hand_faces = geometry(self.meshes['RightHand:0'])
        local = [inverse_hand @ p for p in hand_points]
        palm = Vector(self.contact['palm_hand_local'])
        normal = Vector(self.contact['palm_normal_hand_local'])
        self.palm_faces = []
        for face in hand_faces:
            a, b, c = [local[i] for i in face[:3]]
            if ((a+b+c)/3-palm).length < 5 and (b-a).cross(c-a).normalized().dot(normal) > .35:
                self.palm_faces.append(face)
        if not self.palm_faces:
            raise ValueError('actual hand mesh has no palm patch at supplied landmark')
        self.cuff_pairs = []
        cuff_candidates = []
        hand, _ = geometry(self.meshes['RightHand:0'])
        for name in ('Arms', 'UpperBody'):
            if name not in self.meshes:
                continue
            points, _ = geometry(self.meshes[name])
            for hi, hp in enumerate(hand):
                near = min(range(len(points)), key=lambda i: (points[i]-hp).length_squared)
                gap = (points[near]-hp).length
                cuff_candidates.append((hi, name, near, gap))
        self.cuff_pairs = sorted(cuff_candidates, key=lambda entry: entry[3])[:32]

    def mesh_provenance(self):
        source = ROOT/'mod/meshes/drivables/hap_horse/horse_creature.nif'
        installed = Path('D:/Modding/VNV/mods/New Vegas Drivables/meshes/drivables/hap_horse/horse_creature.nif')
        self.set_time(0, False)
        bpy.ops.object.select_all(action='DESELECT')
        self.horse.select_set(True)
        bpy.context.view_layer.objects.active = self.horse
        before = set(self.scene.objects)
        bpy.ops.import_scene.nif(filepath=str(source), process='GEOMETRY_ONLY',
                                animation=False, scale_correction=1.0)
        created = [o for o in self.scene.objects if o not in before]
        imported = {re.sub(r'\.\d+$', '', o.name): o for o in created if o.type == 'MESH'}
        pairs, reports = [], {}
        for name, existing in self.meshes.items():
            if existing.parent != self.horse:
                continue
            native = imported.get(name)
            if native is None:
                raise ValueError('current horse NIF lacks preview mesh: '+name)
            if not any(m.type == 'ARMATURE' and m.object == self.horse for m in native.modifiers):
                raise ValueError('native mesh did not bind to study horse: '+name)
            expected, faces = geometry(existing)
            actual, native_faces = geometry(native)
            kd = KDTree(len(expected))
            for index, point in enumerate(expected):
                kd.insert(point, index)
            kd.balance()
            mapping = [kd.find(point)[1] for point in actual]
            reverse = KDTree(len(actual))
            for index, point in enumerate(actual):
                reverse.insert(point, index)
            reverse.balance()
            reverse_error = max(reverse.find(point)[2] for point in expected)
            reports[name] = {'preview_vertices': len(expected), 'native_vertices': len(actual),
                             'preview_faces': len(faces), 'native_faces': len(native_faces),
                             'max_world_vertex_error': reverse_error}
            pairs.append((name, existing, native, mapping))
        for seconds in (0, .2, .4, .6):
            self.set_time(seconds, False)
            for name, existing, native, mapping in pairs:
                expected, _ = geometry(existing)
                actual, _ = geometry(native)
                error = max((point-expected[index]).length for point, index in zip(actual, mapping))
                reports[name]['max_world_vertex_error'] = max(error, reports[name]['max_world_vertex_error'])
        for obj in created:
            bpy.data.objects.remove(obj, do_unlink=True)
        return {'current_nif': str(source), 'sha256': digest(source),
                'installed_matches': installed.exists() and digest(installed) == digest(source),
                'sample_times_seconds': [0, .2, .4, .6], 'meshes': reports,
                'passed': all(v['max_world_vertex_error'] < EPSILON for v in reports.values())}

    def exported_roundtrip(self, export_paths=None, authoring=None, sample_times=None):
        sys.path.insert(0, str(ROOT/'tools'))
        import render_hap_horse_rider_composite as composite
        from horse_motion_import import install
        from horse_affinity_import import continuous_quaternions
        install()
        document = json.loads((authoring or WORK/'authoring.json').read_text())
        imported, masks, sources, repairs = {}, {}, {}, {}
        def blender_name(name):
            for letter in ('L', 'R'):
                prefix = 'Bip01 '+letter+' '
                if name.startswith(prefix):
                    return 'Bip01 '+name[len(prefix):]+'.'+letter
            return name
        for kind, actor in (('horse', self.horse), ('rider', self.rider)):
            path = export_paths[kind] if export_paths else WORK/'exports'/('MovingCare_'+kind.title()+'_Trot_R.kf')
            sources[kind] = {'path': str(path), 'sha256': digest(path)}
            imported[kind] = composite.import_kf(actor, str(path), sample_fps=960)
            repairs[kind] = continuous_quaternions(imported[kind])
            masks[kind] = [blender_name(name) for name in document[kind+'_mask']]
        self.scene.render.fps = int(self.fps)
        self.scene.render.fps_base = 1
        rows = []
        for seconds in sample_times or (0, .45, .9, 1.6, 2.2, 2.75, 3.2):
            self.set_time(seconds, True)
            expected = self.capture()
            self.set_time(seconds, False)
            base = self.capture()
            overlays = {}
            for kind, actor in (('horse', self.horse), ('rider', self.rider)):
                start, end = map(float, imported[kind].frame_range)
                overlays[kind] = composite.sample_basis(actor, imported[kind], start+(end-start)*seconds/self.duration)
            for kind, actor in (('horse', self.horse), ('rider', self.rider)):
                actor.animation_data.action = None
                actor.matrix_world = base['placement'][actor.name].copy()
                for bone in actor.pose.bones:
                    bone.matrix_basis = base['basis'][actor.name][bone.name].copy()
                for name in masks[kind]:
                    bp, _, bs = base['basis'][actor.name][name].decompose()
                    op, oq, _ = overlays[kind][name].decompose()
                    actor.pose.bones[name].matrix_basis = Matrix.LocRotScale(op if kind == 'horse' else bp, oq, bs)
            bpy.context.view_layer.update()
            actual = self.capture()
            vertex_errors = {name: maximum_distance(expected['meshes'][name][0], actual['meshes'][name][0])
                             for name in self.meshes}
            matrix_error = max(abs(a-b) for actor in expected['bones'] for name in expected['bones'][actor]
                               for ra, rb in zip(expected['bones'][actor][name], actual['bones'][actor][name])
                               for a, b in zip(ra, rb))
            rows.append({'seconds': seconds, 'max_world_matrix_component_error': matrix_error,
                         'skin_vertex_error_by_mesh': vertex_errors})
        result = {'sources': sources, 'samples': rows, 'preview_hemisphere_repairs': repairs,
                  'method': 'reimport serialized KF pair, overlay declared rider rotations and horse rotations/translations onto matching advancing base; retain base scales and rider translations',
                  'max_world_matrix_component_error': max(r['max_world_matrix_component_error'] for r in rows),
                  'max_skin_vertex_error': max(e for r in rows for e in r['skin_vertex_error_by_mesh'].values()),
                  'native_playback_tested': False}
        result['passed'] = max(result['max_world_matrix_component_error'], result['max_skin_vertex_error']) < EPSILON
        return result

    def set_time(self, seconds, care):
        self.rider.animation_data.action = self.care if care else self.base
        self.horse.animation_data.action = self.horse_care if care else self.horse_base
        frame = self.start + seconds*self.fps
        self.scene.frame_set(math.floor(frame), subframe=frame-math.floor(frame))
        bpy.context.view_layer.update()

    def capture(self):
        return {'bones': {o.name: {b.name: (o.matrix_world @ b.matrix).copy() for b in o.pose.bones}
                          for o in self.armatures},
                'basis': {o.name: {b.name: b.matrix_basis.copy() for b in o.pose.bones} for o in self.armatures},
                'placement': {o.name: o.matrix_world.copy() for o in self.armatures},
                'meshes': {name: geometry(obj) for name, obj in self.meshes.items()}}

    def compare(self, before, seconds):
        after = self.capture()
        supports, translations, scales, changed = {}, {}, {}, {}
        for actor, allowed, world_allowed in ((self.rider, RIDER_MASK, self.right_world),
                                              (self.horse, self.changed_horse, self.horse_world)):
            stable = [n for n in before['bones'][actor.name] if n not in world_allowed]
            if actor == self.rider:
                stable += ['Bip01 Hand.L'] + [b.name for b in actor.data.bones['Bip01 Hand.L'].children_recursive]
            supports[actor.name] = max((
                max(abs(a-b) for ra, rb in zip(before['bones'][actor.name][n], after['bones'][actor.name][n])
                    for a, b in zip(ra, rb)) for n in stable), default=0)
            changed[actor.name] = []
            translations[actor.name], scales[actor.name] = 0, 0
            for name, source in before['basis'][actor.name].items():
                result = after['basis'][actor.name][name]
                pa, qa, sa = source.decompose()
                pb, qb, sb = result.decompose()
                if actor == self.rider or name not in self.changed_horse:
                    translations[actor.name] = max(translations[actor.name], (pa-pb).length)
                scales[actor.name] = max(scales[actor.name], (sa-sb).length)
                error = max(abs(a-b) for ra, rb in zip(source, result) for a, b in zip(ra, rb))
                if error > EPSILON:
                    changed[actor.name].append(name)
                    if name not in allowed:
                        raise ValueError('unexpected changed local track: '+actor.name+'/'+name)
        stable_skin = {name: maximum_distance(before['meshes'][name][0], after['meshes'][name][0], indices)
                       for name, indices in self.stable_vertices.items()}
        body = tree(*after['meshes']['Horse Body'])
        original_body = tree(*before['meshes']['Horse Body'])
        right = after['meshes']['RightHand:0']
        original_right = before['meshes']['RightHand:0']
        hand = collision(body, *right)
        for witness in hand['deepest_vertices']:
            vertex = self.meshes['RightHand:0'].data.vertices[witness['index']]
            witness['skin_weights'] = {self.meshes['RightHand:0'].vertex_groups[g.group].name: g.weight for g in vertex.groups}
        triangle = [after['meshes']['Horse Body'][0][i] for i in self.contact['triangle']]
        target = sum((point*w for point, w in zip(triangle, self.contact['barycentric'])), Vector())
        closest, palm_normal, _, palm_gap = tree(right[0], self.palm_faces).find_nearest(target)
        neck_normal = (triangle[1]-triangle[0]).cross(triangle[2]-triangle[0]).normalized()
        original_hand = collision(original_body, *original_right)
        arm = {}
        for name, indices in self.arm_vertices.items():
            if not indices:
                continue
            points, faces = after['meshes'][name]
            selected = set(indices)
            faces = [face for face in faces if any(i in selected for i in face)]
            distances = [signed_distance(body, points[i]) for i in indices]
            arm[name] = {'penetration': max(0, -min(distances)),
                         'triangle_intersections': len(body.overlap(tree(points, faces)))}
        tack = {}
        rein_body = {}
        for name in ('Saddle', 'Reins Head', 'Mounted Reins L', 'Mounted Reins R'):
            if name not in after['meshes']:
                continue
            tack[name] = collision(tree(*after['meshes'][name]), *right)
            tack[name]['baseline_triangle_intersections'] = len(tree(*before['meshes'][name]).overlap(tree(*original_right)))
            if name.startswith('Mounted Reins'):
                selected = [v.index for v in self.meshes[name].data.vertices if any(
                    g.weight > .5 and self.meshes[name].vertex_groups[g.group].name.startswith('DrvHorseRein') for g in v.groups)]
                current = [signed_distance(body, after['meshes'][name][0][i]) for i in selected]
                previous = [signed_distance(original_body, before['meshes'][name][0][i]) for i in selected]
                rein_body[name] = {'tested_grip_and_guide_vertices': len(selected),
                    'penetration': max((max(0, -d) for d in current), default=0),
                    'baseline_penetration': max((max(0, -d) for d in previous), default=0),
                    'new_penetration': max((max(0, -d)-max(0, -b) for d, b in zip(current, previous)), default=0),
                    'triangle_intersections': len(body.overlap(tree(*after['meshes'][name]))),
                    'baseline_triangle_intersections': len(original_body.overlap(tree(*before['meshes'][name])))}
                if selected:
                    worst = min(range(len(selected)), key=lambda i: current[i])
                    index = selected[worst]
                    closest, normal, face, _ = body.find_nearest(after['meshes'][name][0][index])
                    rein_body[name]['deepest_vertex'] = {'index': index, 'signed_distance': current[worst],
                        'position': list(after['meshes'][name][0][index]), 'nearest_horse_point': list(closest),
                        'nearest_horse_normal': list(normal), 'horse_face': face,
                        'skin_weights': {self.meshes[name].vertex_groups[g.group].name: g.weight
                                         for g in self.meshes[name].data.vertices[index].groups}}

        cuff = max((abs((right[0][hi]-after['meshes'][name][0][ai]).length-
                        (original_right[0][hi]-before['meshes'][name][0][ai]).length)
                    for hi, name, ai, gap in self.cuff_pairs), default=0)
        return {'seconds': seconds, 'hand': hand, 'baseline_hand': original_hand, 'right_arm': arm,
                'stable_world_matrix_error': supports, 'stable_skin_vertex_error': stable_skin,
                'local_translation_error': translations, 'local_scale_error': scales,
                'changed_local_tracks': changed, 'cuff_gap_change': cuff,
                'palm_surface_gap': palm_gap, 'palm_horse_normal_dot': palm_normal.dot(neck_normal),
                'left_wrist_excursion': (after['bones']['Rider']['Bip01 Hand.L'].translation-
                                        before['bones']['Rider']['Bip01 Hand.L'].translation).length,
                'left_hand_skin_vertex_change': maximum_distance(before['meshes']['LeftHand:0'][0], after['meshes']['LeftHand:0'][0]),
                'wrist_world': list(after['bones']['Rider']['Bip01 Hand.R'].translation),
                'wrist_world_quaternion': list(after['bones']['Rider']['Bip01 Hand.R'].to_quaternion()),
                'hand_centroid_excursion': (centroid(right[0])-centroid(original_right[0])).length,
                'hand_max_vertex_excursion': maximum_distance(right[0], original_right[0]),
                'elbow_excursion': (after['bones']['Rider']['Bip01 Forearm.R'].translation-
                                     before['bones']['Rider']['Bip01 Forearm.R'].translation).length,
                'wrist_rotation_difference': rotation_difference(after['bones']['Rider']['Bip01 Hand.R'],
                                                                before['bones']['Rider']['Bip01 Hand.R']),
                'right_rein_grip_gap': (after['bones']['Rider']['Bip01 Hand.R'].translation-
                                        after['bones']['Horse']['DrvHorseReinGripR'].translation).length,
                'tack': tack, 'rein_body': rein_body}

    def at(self, seconds):
        self.set_time(seconds, False)
        before = self.capture()
        self.set_time(seconds, True)
        return self.compare(before, seconds)

    def release(self, cut, duration=.2, hz=144):
        self.set_time(cut, True)
        captured = self.capture()
        rows = []
        for index in range(math.ceil(duration*hz)+1):
            elapsed = min(duration, index/hz)
            self.set_time(cut+elapsed, False)
            base = self.capture()
            for actor, allowed in ((self.rider, RIDER_MASK), (self.horse, self.changed_horse)):
                actor.animation_data.action = None
                for name in allowed:
                    if name not in actor.pose.bones:
                        continue
                    actor.pose.bones[name].matrix_basis = blend_basis(
                        captured['basis'][actor.name][name], base['basis'][actor.name][name], elapsed/duration)
            bpy.context.view_layer.update()
            rows.append(self.compare(base, cut+elapsed))
        return rows


def aggregate(rows):
    velocities, angular_velocities = [], []
    for a, b in zip(rows, rows[1:]):
        dt = b['seconds']-a['seconds']
        if dt <= 0:
            continue
        velocities.append((Vector(b['wrist_world'])-Vector(a['wrist_world'])).length/dt)
        qa, qb = a['wrist_world_quaternion'], b['wrist_world_quaternion']
        norm = math.sqrt(sum(v*v for v in qa)*sum(v*v for v in qb))
        angle = math.degrees(2*math.acos(min(1, abs(sum(x*y for x, y in zip(qa, qb)))/norm)))
        angular_velocities.append(angle/dt)
    return {'samples': len(rows),
            'max_wrist_world_speed_units_per_second': max(velocities, default=0),
            'max_wrist_world_angular_speed_degrees_per_second': max(angular_velocities, default=0),
            'max_hand_penetration': max(r['hand']['penetration'] for r in rows),
            'max_hand_triangle_intersections': max(r['hand']['triangle_intersections'] for r in rows),
            'min_hand_surface_gap': min(r['hand']['clearance'] for r in rows),
            'min_palm_surface_gap': min(r['palm_surface_gap'] for r in rows),
            'max_palm_surface_gap': max(r['palm_surface_gap'] for r in rows),
            'max_palm_horse_normal_dot': max(r['palm_horse_normal_dot'] for r in rows),
            'max_baseline_hand_penetration': max(r['baseline_hand']['penetration'] for r in rows),
            'max_arm_penetration': max((v['penetration'] for r in rows for v in r['right_arm'].values()), default=0),
            'max_arm_triangle_intersections': max((v['triangle_intersections'] for r in rows for v in r['right_arm'].values()), default=0),
            'max_protected_world_matrix_error': max(v for r in rows for v in r['stable_world_matrix_error'].values()),
            'max_protected_skin_vertex_error': max(v for r in rows for v in r['stable_skin_vertex_error'].values()),
            'max_limb_translation_change': max(v for r in rows for v in r['local_translation_error'].values()),
            'max_limb_scale_change': max(v for r in rows for v in r['local_scale_error'].values()),
            'max_hand_centroid_excursion': max(r['hand_centroid_excursion'] for r in rows),
            'max_hand_vertex_excursion': max(r['hand_max_vertex_excursion'] for r in rows),
            'max_elbow_excursion': max(r['elbow_excursion'] for r in rows),
            'max_cuff_gap_change': max(r['cuff_gap_change'] for r in rows),
            'max_left_hand_skin_vertex_change': max(r['left_hand_skin_vertex_change'] for r in rows),
            'max_left_wrist_excursion': max(r['left_wrist_excursion'] for r in rows),
            'max_right_rein_grip_gap': max(r['right_rein_grip_gap'] for r in rows),
            'rein_body': {name: {'max_new_penetration': max(r['rein_body'][name]['new_penetration'] for r in rows),
                                 'max_penetration': max(r['rein_body'][name]['penetration'] for r in rows),
                                 'max_baseline_penetration': max(r['rein_body'][name]['baseline_penetration'] for r in rows),
                                 'max_new_triangle_intersections': max(r['rein_body'][name]['triangle_intersections']-r['rein_body'][name]['baseline_triangle_intersections'] for r in rows),
                                 'max_triangle_intersections': max(r['rein_body'][name]['triangle_intersections'] for r in rows),
                                 'max_baseline_triangle_intersections': max(r['rein_body'][name]['baseline_triangle_intersections'] for r in rows)}
                          for name in rows[0]['rein_body']},
            'changed_local_tracks': {actor: sorted({n for r in rows for n in r['changed_local_tracks'][actor]})
                                     for actor in ('Rider', 'Horse')},
            'tack': {name: {'max_hand_intersections': max(r['tack'][name]['triangle_intersections'] for r in rows),
                            'max_baseline_hand_intersections': max(r['tack'][name]['baseline_triangle_intersections'] for r in rows),
                            'minimum_hand_gap': min(r['tack'][name]['clearance'] for r in rows)}
                     for name in rows[0]['tack']}}


def measured_failures(summary, label, contact=False):
    failures = []
    if summary['max_hand_penetration'] > EPSILON or summary['max_hand_triangle_intersections']:
        failures.append(label+': hand enters horse')
    if summary['max_arm_penetration'] > EPSILON or summary['max_arm_triangle_intersections']:
        failures.append(label+': right-arm skin enters horse')
    for key in ('max_protected_world_matrix_error', 'max_protected_skin_vertex_error',
                'max_limb_translation_change', 'max_limb_scale_change'):
        if summary[key] > EPSILON:
            failures.append(label+': '+key)
    if summary['max_left_wrist_excursion'] > LIMITS['left_wrist']:
        failures.append(label+': left grip wrist drift')
    if summary['max_left_hand_skin_vertex_change'] > LIMITS['left_hand_skin']:
        failures.append(label+': left hand skin drift')
    if any(v['max_new_penetration'] > EPSILON or v['max_new_triangle_intersections'] > 0 for v in summary['rein_body'].values()):
        failures.append(label+': rein grip or guide skin enters horse beyond baseline')
    if contact:
        interval = summary['intended_contact']
        if interval['max_palm_surface_gap'] > LIMITS['contact_palm_gap']:
            failures.append(label+': palm misses intended contact surface')
        if interval['max_palm_horse_normal_dot'] > LIMITS['contact_normal_dot']:
            failures.append(label+': palm does not face the contact surface')
        if summary['max_hand_centroid_excursion'] < LIMITS['minimum_visible_hand_excursion']:
            failures.append(label+': hand excursion is less than eight game units')
    return failures


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--scene', type=Path, default=WORK/'moving-care-trot.blend')
    parser.add_argument('--rates', type=int, nargs='+', default=[30, 60, 144])
    parser.add_argument('--sample-times', type=float, nargs='+')
    args = parser.parse_args(sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else [])
    scene_hash = digest(args.scene)
    authoring_hash = digest(WORK/'authoring.json')
    review = Review(args.scene)
    output = WORK/'review'
    output.mkdir(parents=True, exist_ok=True)
    if args.sample_times:
        rows = [review.at(t) for t in args.sample_times]
        (output/'diagnostic-samples.json').write_text(json.dumps(rows, indent=2)+'\n')
        print('DIAGNOSTIC', json.dumps(aggregate(rows)), flush=True)
        return
    result = {'scene': str(args.scene), 'scene_sha256': scene_hash, 'authoring_sha256': authoring_hash, 'validator_sha256': digest(Path(__file__)),
              'duration_seconds': review.duration, 'fps': review.fps,
              'method': 'saved Blender actions sampled independently; evaluated actual mesh vertices and triangle intersections',
              'rates': {}, 'releases': {}, 'thresholds': LIMITS,
              'contact_interval_seconds': review.contact['interval'],
              'release_reference': {'duration_seconds': .2, 'weight': 'linear',
                                    'method': 'captured care local pose blends to an advancing base; saddle placement keeps advancing'},
              'cuff_probe': {'method': '32 closest hand/outfit vertex pairs at baseline frame zero; proximity probes, not a welded boundary claim',
                             'pairs': len(review.cuff_pairs),
                             'baseline_gap_range': [min(p[3] for p in review.cuff_pairs), max(p[3] for p in review.cuff_pairs)]},
              'horse_mesh_provenance': review.mesh_provenance(),
              'limits': ['Offline source sweep and seven-time KF skinned readback only; native scheduling, clocks and blending are unproven.',
                         'One straight trot phase and one male outfit are sampled; other gaits, start phases, bodies and slopes are unproven.',
                         'Ray-parity signed distances assume closed body geometry; explicit triangle intersections are also reported.',
                         'Cancellation is a reference local-pose quaternion blend to an advancing base, not a reproduction of the native blender.',
                         'Right rein endpoint separation is reported; whether its release looks credible requires the companion visual review.',
                         'Tack is open surface geometry: its vertex signed distances are descriptive, while explicit triangle intersections are authoritative.',
                         'The 0.5-unit left-hand skin budget allows cuff deformation; the grip wrist itself must match base within0.002unit.',
                         'Discrete 30/60/144 Hz samples cannot exclude between-sample collisions.']}
    source_failures = []
    if not result['horse_mesh_provenance']['passed']:
        source_failures.append('preview horse skin differs from current native horse NIF')
    if not result['horse_mesh_provenance']['installed_matches']:
        source_failures.append('current horse NIF differs from installed horse NIF')
    for hz in args.rates:
        rows = [review.at(min(review.duration, i/hz)) for i in range(math.ceil(review.duration*hz)+1)]
        summary = aggregate(rows)
        summary['intended_contact'] = aggregate([r for r in rows if review.contact['interval'][0] <= r['seconds'] <= review.contact['interval'][1]])
        result['rates'][str(hz)] = summary
        (output/f'geometry-{hz}hz.json').write_text(json.dumps(rows, indent=2)+'\n')
        print('MOVING_CARE_REVIEW', hz, json.dumps(summary), flush=True)
    result['exported_skinned_roundtrip'] = review.exported_roundtrip()
    if not result['exported_skinned_roundtrip']['passed']:
        source_failures.append('serialized overlays differ from source skin or world bones')
    for cut in (.25, .65, 1.1, 1.6, 2.2, 2.75):
        if cut+.2 > review.duration:
            continue
        rows = review.release(cut)
        result['releases'][str(cut)] = aggregate(rows)
        (output/f'release-{cut:g}.json').write_text(json.dumps(rows, indent=2)+'\n')
    if scene_hash != digest(args.scene) or authoring_hash != digest(WORK/'authoring.json'):
        source_failures.append('source changed while measuring; rerun against a frozen revision')
    gesture_failures = [error for hz, summary in result['rates'].items()
                        for error in measured_failures(summary, 'rate '+hz, contact=True)]
    release_failures = [error for cut, summary in result['releases'].items()
                        for error in measured_failures(summary, 'release '+cut)]
    failures = source_failures+gesture_failures+release_failures
    result.update({'source_failures': source_failures, 'gesture_failures': gesture_failures,
                   'reference_release_failures': release_failures, 'failures': failures,
                   'passed_completed_gesture': not source_failures and not gesture_failures,
                   'passed_reference_release': not source_failures and not release_failures,
                   'passed_sampled_geometry': not failures, 'ready_for_native_integration': False})
    (output/'independent-review.json').write_text(json.dumps(result, indent=2)+'\n')
    print('MOVING_CARE_REVIEW_RESULT', json.dumps({'passed': not failures, 'failures': failures}), flush=True)


if __name__ == '__main__':
    main()
