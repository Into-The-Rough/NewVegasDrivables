import configparser
import json
import math
import os
from pathlib import Path
import sys
import wave

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from pyffi.formats.nif import NifFormat

from build_vehicle_onebody import load, scene_metrics, world_map, transform_point
from build_fleet_punctures import process as punctures, SPECS
from validate_motorcycle_rider_kf import animation_pose
from encode_ogg_sounds import shipped_master

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/street_cleaner'
MESH = ROOT / 'mod/meshes/drivables/street_cleaner'


def preview(visual, driver):
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    from matplotlib.collections import PolyCollection
    worlds = world_map(visual.roots[0])
    triangles = []
    for shape in visual.get_global_iterator():
        if isinstance(shape, NifFormat.NiTriShape):
            points = np.array([transform_point(worlds[id(shape)], v) for v in shape.data.vertices])
            triangles.extend(points[list(t)] for t in shape.data.get_triangles())
    fig, axes = plt.subplots(2, 1, figsize=(14, 9))
    chains = [['Bip01 Pelvis', 'Bip01 Spine', 'Bip01 Neck', 'Bip01 Head']]
    for side in ('L', 'R'):
        chains += [[f'Bip01 {side} {p}' for p in ('Clavicle', 'UpperArm', 'Forearm', 'Hand', 'Finger1')],
            [f'Bip01 {side} {p}' for p in ('Thigh', 'Calf', 'Foot')]]
    for axis, dims in zip(axes, [(0, 2), (0, 1)]):
        axis.add_collection(PolyCollection([t[:, dims] for t in triangles], facecolors='#dad9d4', edgecolors='#97958c', linewidths=0.2, alpha=0.7))
        for chain in chains:
            points = np.array([driver['pose_points'][n] for n in chain])
            axis.plot(points[:, dims[0]], points[:, dims[1]], 'o-', color='#bc3c29', linewidth=2, markersize=4)
        axis.autoscale_view()
        axis.set_aspect('equal')
        axis.grid(alpha=0.2)
        axis.set_xlabel('forward X / game units')
        axis.set_ylabel('height Z' if dims[1] == 2 else 'left Y')
    axes[0].set_title('Street cleaner: original seat and controls with fitted driver skeleton')
    fig.tight_layout()
    fig.savefig(WORK / 'driver_fit.png', dpi=150)
    plt.close(fig)


def main():
    report = json.loads((WORK / 'build_report.json').read_text())
    data = load(MESH / 'street_cleaner_onebody.nif')
    root = data.roots[0]
    blocks = list(data.get_global_iterator())
    nodes = {}
    for block in blocks:
        if isinstance(block, NifFormat.NiNode):
            nodes.setdefault(block.name.decode(), []).append(block)
    for name in ('Bip01', 'Base', 'RotControl', 'Body', 'SteerFL', 'SteerFR', 'SweepBrush', *report['wheel_centres']):
        assert len(nodes.get(name, [])) == 1, name
    assert isinstance(root, NifFormat.BSFadeNode)
    bodies = [b for b in blocks if isinstance(b, NifFormat.bhkRigidBody)]
    assert len(bodies) == 1
    body = bodies[0]
    assert body.mass == 600 and body.motion_system == 3 and body.quality_type == 5
    assert body.havok_col_filter.layer == body.havok_col_filter_copy.layer == 35
    assert body.havok_col_filter.flags_and_part_number == body.havok_col_filter_copy.flags_and_part_number == 0
    assert isinstance(body.shape, NifFormat.bhkListShape) and body.shape.num_sub_shapes == 2
    chassis, roller = body.shape.sub_shapes
    assert isinstance(chassis, NifFormat.bhkConvexVerticesShape)
    assert isinstance(roller, NifFormat.bhkCapsuleShape)
    assert roller.material.material == NifFormat.Fallout3HavokMaterial.MATRUBBERBALL
    endpoints = np.array([roller.first_point.as_list(), roller.second_point.as_list()]) * 7
    radius = roller.radius * 7
    assert np.allclose(endpoints, ((119, -58, 9), (119, 58, 9)), atol=0.001)
    assert np.allclose([radius, roller.radius_1 * 7, roller.radius_2 * 7], 8, atol=0.001)
    roller_min, roller_max = endpoints.min(0) - radius, endpoints.max(0) + radius
    assert 0.5 < roller_min[2] < 1.5
    assert np.allclose(roller_max - roller_min, (16, 132, 16), atol=0.001)
    #small clutter below the chassis reaches the brush instead of passing through it
    chassis_floor = min(v.z for v in chassis.vertices) * 7
    for side in (-58, 0, 58):
        point = np.array((119, side, 4))
        axis_point = np.array((119, side, 9))
        assert np.linalg.norm(point - axis_point) < radius and point[2] < chassis_floor
    proxy = load(MESH / 'street_cleaner_physproxy.nif').roots[0].collision_object.body
    assert body.center.as_list() == proxy.center.as_list()
    assert body.inertia.as_list() == proxy.inertia.as_list()
    assert [v.as_list() for v in chassis.vertices] == [v.as_list() for v in proxy.shape.vertices]
    worlds = world_map(root)
    for name, expected in report['wheel_centres'].items():
        assert np.allclose(worlds[id(nodes[name][0])][1], expected, atol=0.001), name
        assert expected[2] - report['wheel_radii'][name] >= -0.01
    brush = nodes['SweepBrush'][0]
    assert np.allclose(brush.rotation.as_list(), np.eye(3), atol=0.00001)
    assert np.allclose(worlds[id(brush)][1], report['brush_pivot'], atol=0.001)
    assert np.allclose(endpoints.mean(0), worlds[id(brush)][1], atol=0.001)
    assert len([b for b in brush.tree() if isinstance(b, NifFormat.NiTriShape)]) == 1
    assert all(not getattr(b, 'collision_object', None) for b in brush.tree())
    for suffix in ('', '_hulk', '_onebody'):
        nif = load(MESH / ('street_cleaner' + suffix + '.nif'))
        for texture in (t for b in nif.get_global_iterator() if isinstance(b, NifFormat.BSShaderTextureSet) for t in b.textures if t):
            assert texture.lower() in (b'textures\\vehicles\\streetcleaner01.dds', b'textures\\vehicles\\streetcleaner01_n.dds', b'textures\\vehicles\\streetcleanerhulk01.dds'), texture
    visual = load(MESH / 'street_cleaner.nif')
    stats = scene_metrics(visual.roots[0])
    assert stats[0] == report['render_triangles'] == report['source_triangles'] + 388
    assert np.allclose(stats[2], report['game_bounds']['minimum'], atol=0.01)
    assert np.allclose(stats[3], report['game_bounds']['maximum'], atol=0.01)
    SPECS['street_cleaner'] = ('{wheel}', 0.65, (3.0, 1.0, 1.0, 3.0))
    tyre_result = punctures('street_cleaner', True)
    assert len(tyre_result) == 4
    driver = json.loads((WORK / 'driver_report.json').read_text())
    sequence = load(MESH / 'SpecialIdle_DrvStreetCleaner.kf').roots[0]
    skeleton = load(WORK / 'source/vanilla_skeleton.nif')
    assert sequence.name == b'SpecialIdle_DrvStreetCleaner'
    assert sequence.cycle_type == NifFormat.CycleType.CYCLELOOP
    pose = animation_pose(skeleton, sequence)
    assert driver['runtime_axis_degrees'] == -90
    #native makezrotation(+pi/2) maps (x,y,z) to (y,-x,z), independently of the report
    contacts = {'Bip01 Pelvis': (-125.3, 0, 56),
                'Bip01 L Finger1': (-88.3, 12, 74), 'Bip01 R Finger1': (-88.3, -12, 74),
                'Bip01 L Foot': (-78, 15, 29), 'Bip01 R Foot': (-78, -15, 29)}
    for name, expected in contacts.items():
        value = pose(name.encode())[1]
        point = np.array((-125.3, 0, 0)) + (value[1], -value[0], value[2])
        assert np.allclose(point, expected, atol=0.01), name
    for name, expected in driver['pose_points'].items():
        value = pose(name.encode())[1]
        point = np.array(driver['driver_root']) + np.array((value[1], -value[0], value[2]))
        assert np.allclose(point, expected, atol=0.001), name
    assert max(driver['contact_error_units'].values()) < 0.01
    assert -130 < driver['pelvis'][0] < -100 and 4 < driver['pelvis_above_seat'] < 10
    audio_report = json.loads((WORK / 'audio_report.json').read_text())
    for name, expected in audio_report['files'].items():
        with wave.open(str(shipped_master('sound/fx/drivables/street_cleaner/' + name))) as sound:
            assert (sound.getnchannels(), sound.getsampwidth(), sound.getframerate()) == (1, 2, 44100)
            samples = np.frombuffer(sound.readframes(sound.getnframes()), dtype='<i2') / 32767
        assert np.max(np.abs(samples)) < 0.95
        rms = 20 * np.log10(np.sqrt(np.mean(samples ** 2)))
        assert abs(rms - expected['rms_dbfs']) < 0.05
        if expected['loop']:
            assert abs(samples[-1] - samples[0]) <= np.max(np.abs(np.diff(samples))) * 1.02
    config = configparser.ConfigParser()
    config.read(WORK / 'profile.ini')
    profile = config['Vehicle49']
    assert profile.getfloat('fMass') == body.mass
    assert profile.getint('iNumCompanions') == 0 and profile.getint('bGlassShatter') == 0
    assert profile.getint('bReactorCoolant') == 1 and profile.getint('bTyrePop') == 1
    assert profile.getfloat('fHullHealth') == 1600
    for key, index in [('fDriverSeatFwd', 0), ('fDriverSeatSide', 1), ('fDriverSeatZ', 2)]:
        assert profile.getfloat(key) == driver['driver_root'][index]
    preview(visual, driver)
    result = {'passed': True, 'triangles': stats[0], 'mass_kg': body.mass, 'puncturable_wheels': len(tyre_result),
        'brush_collision': {'shape': 'capsule', 'radius_gu': round(radius, 3),
            'width_gu': round(float(roller_max[1] - roller_min[1]), 3),
            'floor_gu': round(float(roller_min[2]), 3), 'shared_chassis_body': True,
            'spin_applies_force': False},
        'driver_contact_max_error': max(driver['contact_error_units'].values()), 'audio_files': len(audio_report['files']),
        'runtime_tested': False, 'audio_auditioned': False}
    (WORK / 'validation_report.json').write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
