#!/usr/bin/env python3
"""Run the actual profile parser, driving model, spring solver and placement contracts."""
import argparse
import configparser
import json
from pathlib import Path
import subprocess
import tempfile
import numpy as np
from add_industrial_vehicles import SITES, LONG_SITES, runtime_pose, pose
from make_esp import manifest_records

ROOT = Path(__file__).resolve().parents[1]


def function(path, signature):
    source = (ROOT / path).read_text()
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def fixture():
    text = r'''
#include "dynamics/NativeTyreContact.h"
#include "dynamics/TyreDeformation.h"
struct NiVector3 { float x,y,z; NiVector3(float a=0,float b=0,float c=0):x(a),y(b),z(c){} };
class TESObjectREFR; class PlayerCharacter; class Actor; class NiAVObject;
#include "drivables/SuspensionSprings.h"
#include "drivables/MountSuspension.h"
#include "drivables/ChassisPresentation.h"
#include "drivables/ContactSampling.h"
#include "drivables/SuspensionRuntime.h"
#include "drivables/VehicleRecovery.h"
namespace Drivables::RestingVehicle { DROOP }
namespace Drivables::SuspensionRuntime { const WheelFrame& Wheel(unsigned) { std::abort(); } }
namespace Drivables::SuspensionSprings {
static Statistics s_statistics;
constexpr float kSingleTrackRearContactGrace=.045f;
SOLVE
}
'''
    return text.replace('DROOP', function('drivables/RestingVehicle.cpp', 'float Droop(')).replace(
        'SOLVE', function('drivables/SuspensionSprings.cpp', 'WheelResult SolveWheel('))


def native_matrix(angles):
    #0xa59540 multiplies native x*(y*z); each native axis is conventional -angle
    sx, sy, sz = np.sin(angles)
    cx, cy, cz = np.cos(angles)
    return np.array(((1, 0, 0), (0, cx, sx), (0, -sx, cx))) @ np.array(
        ((cy, 0, -sy), (0, 1, 0), (sy, 0, cy))) @ np.array(
        ((cz, sz, 0), (-sz, cz, 0), (0, 0, 1)))


def placement_contracts():
    reports = {name: json.loads((ROOT / f'assets/work/{name}/build_report.json').read_text())
               for name in ('street_cleaner', 'bucket_loader')}
    count = 0
    max_error = 0
    for filename, sites, optional in [('tools/esp_manifest.json', SITES, False),
                                      ('tools/industrial_long15_manifest.json', LONG_SITES, True)]:
        records = {int(r['form_id'], 16): r for r in manifest_records(json.loads((ROOT / filename).read_text()))}
        for index, (_, cabin, base) in enumerate(sites):
            source_id = (0x1000000 | (cabin & 0xFFFFFF)) if optional else cabin
            base_id = (0x1000000 | (base & 0xFFFFFF)) if optional else base
            original = pose(records[source_id])
            anchor = pose(records[base_id])[:3] if base else original[:3]
            report = reports['bucket_loader' if base else 'street_cleaner']
            translation = np.array(report['source_transform']['translation'])
            generated = runtime_pose(original, translation, anchor)
            live_id = 0x3000800 + 2*index if optional else 0x1000D50 + 2*index
            actual = pose(records[live_id])
            original_rotation = native_matrix(original[3:])
            runtime_rotation = native_matrix(actual[3:])
            assert np.max(np.abs(np.array(actual[:3])-generated[:3])) < .006
            for point in ((0, 0, 0), (100, -50, 20), (-300, 200, 650)):
                source_point = np.array(point)
                authored = source_point * (-1, -1, 1) + translation
                expected = original_rotation @ source_point + anchor
                measured = runtime_rotation @ authored + actual[:3]
                error = np.max(np.abs(expected - measured))
                max_error = max(max_error, error)
                assert error < .006, (filename, index, error)
                count += 1
    print(f'placement: {count} native mixed-Euler source points, max error {max_error:.6f} GU')


def geometry_contracts():
    config = configparser.ConfigParser(interpolation=None)
    config.read(ROOT / 'config/NewVegasDrivables.ini')
    cleaner = config['Vehicle49']
    report = json.loads((ROOT / 'assets/work/street_cleaner/build_report.json').read_text())
    for name, centre in report['wheel_centres'].items():
        front = name[5] == 'F'
        axle = 'F' if front else 'R'
        distance = float(cleaner['fDynamicsFrontDistance' if front else 'fDynamicsRearDistance'])
        assert abs(abs(centre[0]) - distance) < .01
        assert abs(abs(centre[1]) - float(cleaner['fSuspensionHalfTrack' + axle])) < .01
        assert abs(report['wheel_radii'][name] - float(cleaner['wheelRadiusUnit' + axle])) < .01
        assert abs(centre[2] - report['wheel_radii'][name]) < .01
        neutral = 58 - float(cleaner['restLength' + axle]) - float(cleaner['wheelRadiusUnit' + axle])
        down = float(cleaner['WheelTravelDown' + axle])
        assert 0 <= down <= float(cleaner['springTravel' + axle])
        assert abs(neutral - down - float(cleaner['WheelUp' + axle])) < .001
    print('geometry: cleaner axle positions, individual widths, wheel floors and explicit droop match assets')


def main():
    args = argparse.ArgumentParser()
    args.add_argument('--sanitize', action='store_true')
    options = args.parse_args()
    placement_contracts()
    geometry_contracts()
    with tempfile.TemporaryDirectory(prefix='industrial-profiles-') as directory:
        generated = Path(directory) / 'suspension.h'
        generated.write_text(fixture())
        executable = Path(directory) / 'dynamics'
        flags = ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'] if options.sanitize else ['-O2']
        subprocess.run(['g++', '-std=c++17', *flags, '-include', 'tests/msvc_compat.h', '-I', str(ROOT),
                        f'-DINDUSTRIAL_SUSPENSION_FIXTURE="{generated}"', 'tests/IndustrialDynamicsHarness.cpp',
                        'drivables/ConfigDocument.cpp', 'drivables/ProfileConfig.cpp', 'drivables/ConfigKeys.cpp',
                        '-o', str(executable)], cwd=ROOT, check=True)
        subprocess.run([str(executable), 'config/NewVegasDrivables.ini'], cwd=ROOT, check=True)
    print('PASS industrial profiles: production parsing, calibration, dynamics, springs and placement')


if __name__ == '__main__':
    main()
