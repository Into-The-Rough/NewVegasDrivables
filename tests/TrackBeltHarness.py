"""Tracked belts: the lower run built from the drawn links matches the offline proxy builder's, stations cover it, the runtime adapter puts it on the supports' rest plane, each profile's belt thickness is the drawn belt's, and the belt stops fit the belts they should."""
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

#build_phys_proxy pins hashing on import, pin it first so the import does not re-exec
if os.environ.get('PYTHONHASHSEED') != '0':
    os.environ['PYTHONHASHSEED'] = '0'
    os.execve(sys.executable, [sys.executable] + sys.argv, os.environ)

import numpy as np
from pyffi.formats.nif import NifFormat

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / 'tools'))
import build_phys_proxy

VEHICLES = [
    ('Vehicle39', 'pershing', 'pershing/pershing_onebody.nif'),
    ('Vehicle41', 'fo4-tank', 'fo4-tank/fo4_tank_onebody.nif'),
    ('Vehicle42', 'marine-apc', 'marine-apc/marine_apc_onebody.nif'),
    ('Vehicle50', 'bucket_loader', 'bucket_loader/bucket_loader_onebody.nif'),
]
#TrackBeltStops::Fit each belt should take, the shovel's supports stand inside its ground run so its end runs are on the ground
FITS = {'Vehicle39': 0, 'Vehicle41': 0, 'Vehicle42': 0, 'Vehicle50': 2}
FIT_NAMES = ['fits', 'rests inside its stops', 'end run on the ground run']
#game units a profile's belt thickness may differ from the drawn belt's running face
THICKNESS_SLACK = 0.15


def fail(reason):
    sys.exit('FAIL: ' + reason)


def profile(section):
    values, inside = {}, False
    for line in (root / 'config/NewVegasDrivables.ini').read_text(encoding='utf-8', errors='replace').splitlines():
        line = line.strip()
        if line.startswith('['):
            inside = line == '[' + section + ']'
        elif inside and '=' in line and not line.startswith(';'):
            key, value = line.split('=', 1)
            values[key.strip()] = value.strip()
    return values


def name_of(block):
    return block.name.decode() if isinstance(block.name, bytes) else str(block.name)


def read_nif(path):
    data = NifFormat.Data()
    with open(path, 'rb') as stream:
        data.read(stream)
    nodes = {}

    def walk(node, rotation, translation, scale, parent):
        r = node.rotation
        local = np.array([[r.m_11, r.m_21, r.m_31], [r.m_12, r.m_22, r.m_32], [r.m_13, r.m_23, r.m_33]])
        translation = translation + scale * rotation @ np.array([node.translation.x, node.translation.y, node.translation.z])
        rotation, scale = rotation @ local, scale * node.scale
        name = name_of(node)
        if isinstance(node, NifFormat.NiNode):
            nodes.setdefault(name, (translation, parent))
            for child in node.children:
                if child is not None and isinstance(child, NifFormat.NiAVObject):
                    walk(child, rotation, translation, scale, name)

    for block in data.roots:
        if isinstance(block, NifFormat.NiNode):
            walk(block, np.eye(3), np.zeros(3), 1.0, None)
    return nodes


def belt_vertices(path):
    """each side's drawn belt in the root frame: its skinned TrackL/TrackR shape or the shapes hung under its links"""
    data = NifFormat.Data()
    with open(path, 'rb') as stream:
        data.read(stream)
    found = {'L': [], 'R': []}

    def walk(node, rotation, translation, scale, side):
        r = node.rotation
        local = np.array([[r.m_11, r.m_21, r.m_31], [r.m_12, r.m_22, r.m_32], [r.m_13, r.m_23, r.m_33]])
        translation = translation + scale * rotation @ np.array([node.translation.x, node.translation.y, node.translation.z])
        rotation, scale = rotation @ local, scale * node.scale
        name = name_of(node)
        if re.fullmatch(r'Trk[LR]\d\d', name):
            side = name[3]
        if isinstance(node, NifFormat.NiGeometry) and node.data is not None:
            owner = name[-1] if name in ('TrackL', 'TrackR') else side
            if owner:
                skin = node.skin_instance
                if skin is not None:
                    t = skin.data.skin_transform
                    if abs(t.scale - 1) > 1e-4 or max(abs(t.translation.x), abs(t.translation.y), abs(t.translation.z)) > 1e-4:
                        fail('%s %s skin transform is not identity' % (path.name, name))
                v = np.array([[p.x, p.y, p.z] for p in node.data.vertices])
                found[owner].append(v @ rotation.T * scale + translation)
        if isinstance(node, NifFormat.NiNode):
            for child in node.children:
                if child is not None and isinstance(child, NifFormat.NiAVObject):
                    walk(child, rotation, translation, scale, side)

    for block in data.roots:
        if isinstance(block, NifFormat.NiNode):
            walk(block, np.eye(3), np.zeros(3), 1.0, None)
    return {side: np.vstack(parts) for side, parts in found.items() if parts}


def running_face(chain, vertices, rear, front):
    """the belt's running face below its link centres over the span, the 90th percentile of 2 unit bins"""
    chain = np.asarray(chain)
    depths = []
    for x in np.arange(rear + 10, front - 10, 2.0):
        centre = np.interp(x, chain[:, 0], chain[:, 1])
        near = vertices[(np.abs(vertices[:, 0] - x) < 1.0) & (vertices[:, 2] < centre + 20)]
        if len(near):
            depths.append(centre - near[:, 2].min())
    return float(np.percentile(depths, 90)) if depths else float('nan')


def links_of(nodes, side):
    found = sorted((int(name[4:]), position) for name, (position, _) in nodes.items()
                   if re.fullmatch('Trk' + side + r'\d\d', name))
    if [index for index, _ in found] != list(range(len(found))):
        fail('link names are not a contiguous Trk%s00.. run' % side)
    return [position for _, position in found]


def report_links(target, side):
    report = json.loads((root / 'assets/work' / target / 'build_report.json').read_text())
    belts = report.get('belts')
    if not belts:
        return None
    return [np.array([frame[3], frame[7], frame[11]]) for frame in belts['Track' + side]['frames']]


def offline_run(target, sides):
    """build_phys_proxy.belt_run over a report holding only these belts"""
    with tempfile.TemporaryDirectory(prefix='track-belt-report-') as folder:
        work = Path(folder) / 'assets' / 'work' / target
        work.mkdir(parents=True)
        belts = {'Track%d' % i: {'frames': [[0, 0, 0, float(p[0]), 0, 1, 0, float(p[1]), 0, 0, 1, float(p[2]), 0, 0, 0, 1]
                                           for p in links]} for i, links in enumerate(sides)}
        (work / 'build_report.json').write_text(json.dumps({'belts': belts}))
        saved = build_phys_proxy.ROOT
        build_phys_proxy.ROOT = folder
        try:
            return build_phys_proxy.belt_run(target)
        finally:
            build_phys_proxy.ROOT = saved


def segment_distance(chain, point):
    best = float('inf')
    for a, b in zip(chain[:-1], chain[1:]):
        d = b - a
        t = 0.0 if not d.any() else min(1.0, max(0.0, float(np.dot(point - a, d) / np.dot(d, d))))
        best = min(best, float(np.hypot(*(point - a - t * d))))
    return best


def compare(label, runtime, offline):
    """the runtime and offline runs are one curve: each one's vertices lie on the other, the ends coincide, and
    a vertex in only one of them is a link on a straight run, which rounding keeps or drops"""
    runtime = np.asarray(runtime, dtype=float)
    offline = np.asarray(offline, dtype=float)
    shared = 0
    for mine, other, name in ((runtime, offline, 'runtime'), (offline, runtime, 'offline')):
        for point in mine:
            distance = segment_distance(other, point)
            if distance > 0.002:
                fail('%s %s vertex %.3f/%.3f lies %.4f off the other run' % (label, name, point[0], point[1], distance))
    for point in runtime:
        shared += np.min(np.max(np.abs(offline - point), axis=1)) <= 0.002
    if np.max(np.abs(runtime[0] - offline[0])) > 0.002 or np.max(np.abs(runtime[-1] - offline[-1])) > 0.002:
        fail('%s run ends differ' % label)
    return len(runtime), len(offline), shared


def main():
    if not hasattr(build_phys_proxy, 'belt_run'):
        fail('tools/build_phys_proxy.py has no belt_run')
    fixtures, setups = [], {}
    for section, target, nif in VEHICLES:
        config = profile(section)
        if config.get('bTracked') != '1':
            fail(section + ' is not a tracked profile')
        front, rear = float(config['fDynamicsFrontDistance']), float(config['fDynamicsRearDistance'])
        if abs(float(config['fProbeFrontPosX']) - front) > 0.01 or abs(float(config['fProbeRearPosX']) + rear) > 0.01:
            fail(section + ' supports and probes disagree')
        nodes = read_nif(root / 'mod/meshes/drivables' / nif)
        empties = []
        for wheel, radius in (('WheelFL', 'wheelRadiusUnitF'), ('WheelFR', 'wheelRadiusUnitF'),
                              ('WheelRL', 'wheelRadiusUnitR'), ('WheelRR', 'wheelRadiusUnitR')):
            position = nodes[wheel][0]
            road = min(np.max(np.abs(p - position)) for name, (p, _) in nodes.items() if name.startswith('TrkWhl'))
            if road > 0.01:
                fail('%s %s is not on a drawn road wheel' % (section, wheel))
            empties.append((wheel, position, float(config[radius])))
        ground = sum(p[2] - r for _, p, r in empties) / 4
        sides = {}
        for side in 'LR':
            links = links_of(nodes, side)
            parents = {nodes['Trk%s%02d' % (side, i)][1] for i in range(len(links))}
            if len(parents) != 1:
                fail('%s %s links have several parents' % (section, side))
            reported = report_links(target, side)
            if reported is not None:
                if len(reported) != len(links) or max(np.max(np.abs(a - b)) for a, b in zip(reported, links)) > 0.001:
                    fail('%s %s report frames differ from the NIF links' % (section, side))
                links = reported
            sides[side] = links
        setups[section] = (target, nif, ground, -rear, front, sides, empties, reported is not None)
        if not float(config.get('fTrackBeltThickness', 0)) > 0:
            fail(section + ' has no fTrackBeltThickness')
        stops = (float(config['fTrackBeltThickness']), ground, float(config['springTravelF']), float(config['springTravelR']),
                 float(config['wheelRadiusUnitF']), float(config['wheelRadiusUnitR']))
        for side in 'LR':
            fixtures.append(('%s_%s' % (section, side), -rear, front, [(p[0], p[1], p[2] - ground) for p in sides[side]], stops))
        fixtures.append(('%s_LR' % section, -rear, front, [(p[0], p[1], p[2] - ground) for side in 'LR' for p in sides[side]], stops))

    with tempfile.TemporaryDirectory(prefix='track-belt-') as folder:
        fixture = Path(folder) / 'belts.txt'
        with open(fixture, 'w') as out:
            for name, rear, front, links, stops in fixtures:
                out.write('%s %.6f %.6f %d %.6f %.6f %.6f %.6f %.6f %.6f\n' % ((name, rear, front, len(links)) + stops))
                out.writelines('%.6f %.6f %.6f\n' % p for p in links)
        binary = Path(folder) / 'track-belt'
        subprocess.run(['g++', '-std=c++17', '-O1', '-Wall', '-ftrivial-auto-var-init=pattern',
                        '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-I', str(root),
                        str(root / 'tests/TrackBeltHarness.cpp'), '-o', str(binary)], check=True)
        output = subprocess.run([str(binary), str(fixture)], check=True, stdout=subprocess.PIPE, text=True).stdout

    chains, stations, fits = {}, {}, {}
    for line in output.splitlines():
        parts = line.split()
        if parts and parts[0] == 'chain':
            chains.setdefault(parts[1], []).append((float(parts[2]), float(parts[4])))
        elif parts and parts[0] == 'station':
            stations.setdefault(parts[1], []).append([float(v) for v in parts[3:11]])
        elif parts and parts[0] == 'stops':
            fits[parts[1]] = (int(parts[2]), [(float(parts[i]), float(parts[i + 1]), parts[i + 2] == '1') for i in range(3, len(parts), 3)])
        elif parts and parts[0] == 'PASS:':
            print(line)

    for section, (target, nif, ground, rear, front, sides, empties, reported) in setups.items():
        print('%s %s: links %d/%d from %s, supports %s' % (section, target, len(sides['L']), len(sides['R']),
              'build_report.json (matches the NIF)' if reported else nif,
              ' '.join('%s %.2f/%.2f r %.2f' % (w, p[0], p[2], r) for w, p, r in empties)))
        print('  support rest plane z %.3f (mean empty z minus wheel radius), span %.1f..%.1f' % (ground, rear, front))
        for side in ('L', 'R', 'LR'):
            name = '%s_%s' % (section, side)
            runtime = [(x, z + ground) for x, z in chains[name]]
            if side == 'LR' and reported:
                offline = build_phys_proxy.belt_run(target)
            else:
                offline = offline_run(target, [sides[s] for s in (side if side != 'LR' else 'LR')])
            kept, total, shared = compare(name, runtime, offline)
            print('  %s run %d vertices, offline %d, %d shared point for point, the rest collinear within 0.002'
                  % (side, kept, total, shared))
        for side in 'LR':
            rows = stations['%s_%s' % (section, side)]
            if len(rows) != 11:
                fail('%s %s station count' % (section, side))
            print('  %s stations ' % side + ' '.join('%.1f/%.2f%s' % (r[0], r[2], 's' if r[7] else 'e') for r in rows))
        belts = belt_vertices(root / 'mod/meshes/drivables' / nif)
        thickness = float(profile(section)['fTrackBeltThickness'])
        for side in 'LR':
            name = '%s_%s' % (section, side)
            face = running_face(chains[name], belts[side] - np.array([0, 0, ground]), rear, front)
            if not abs(face - thickness) <= THICKNESS_SLACK:
                fail('%s %s drawn running face %.2f below the link centres, profile fTrackBeltThickness %.2f' % (section, side, face, thickness))
            fit, stops = fits[name]
            span = min(z for x, z, sprung in stops if sprung)
            end = min(z for x, z, sprung in stops if not sprung)
            print('  %s belt stops: running face %.2f (profile %.2f), rest clearance span %.2f end %.2f, %s' % (side, face, thickness,
                  span, end, FIT_NAMES[fit]))
            if fit != FITS[section]:
                fail('%s %s belt stops %s, expected %s' % (section, side, FIT_NAMES[fit], FIT_NAMES[FITS[section]]))

    adapter_check()
    print('PASS: lower runs match build_phys_proxy.belt_run on four tracked vehicles, stations bounded and classified, belt thickness drawn, belt stops fit where expected')


ADAPTER = r'''
#include "dynamics/TrackBelt.h"
#include <immintrin.h>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
template<unsigned long N, class... A> int sprintf_s(char (&buffer)[N], const char* format, A... args) { return std::snprintf(buffer, N, format, args...); }
using UInt8 = unsigned char;
using UInt32 = unsigned;
struct NiVector3 {
	float x = 0, y = 0, z = 0;
	NiVector3() = default;
	NiVector3(float a, float b, float c) : x(a), y(b), z(c) {}
	explicit NiVector3(__m128 v) { float a[4]; _mm_storeu_ps(a, v); x = a[0]; y = a[1]; z = a[2]; }
};
struct NiMatrix33 {
	float cr[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
	__m128 MultiplyVector(__m128 value) const {
		NiVector3 v(value);
		return _mm_set_ps(0, cr[2][0] * v.x + cr[2][1] * v.y + cr[2][2] * v.z,
			cr[1][0] * v.x + cr[1][1] * v.y + cr[1][2] * v.z, cr[0][0] * v.x + cr[0][1] * v.y + cr[0][2] * v.z);
	}
};
struct NiTransform { NiMatrix33 rotate; NiVector3 translate; float scale = 1; };
struct NiAVObject { NiAVObject* m_parent = nullptr; NiTransform m_transformLocal; const char* name = ""; };
struct Config { float wheelRadF = 0, wheelRadR = 0, dynamicsFrontDistance = 0, dynamicsRearDistance = 0, trackBeltThickness = 0; };
inline float EffectiveDynamicsFrontDistance(const Config& c) { return c.dynamicsFrontDistance > 0 ? c.dynamicsFrontDistance : 120.0f; }
inline float EffectiveDynamicsRearDistance(const Config& c) { return c.dynamicsRearDistance > 0 ? c.dynamicsRearDistance : 90.0f; }
inline constexpr const char* kWheelNames6[6] = {"WheelFL", "WheelFR", "WheelRL", "WheelRR", "WheelR2L", "WheelR2R"};
static NiAVObject* s_wheels[4];
static char s_logged[512];
UInt8* FindWheelNode(UInt8*, const char* name) {
	for (NiAVObject* wheel : s_wheels) if (wheel && !std::strcmp(wheel->name, name)) return (UInt8*)wheel;
	return nullptr;
}
void Log(const char* format, ...) {
	va_list args; va_start(args, format); vsnprintf(s_logged, sizeof(s_logged), format, args); va_end(args);
}
struct BeltRun { TrackBelt::Station stations[TrackBelt::kStations]; unsigned count; float rear, front; float ground; };
@adapter@
int main() {
	NiAVObject root, hull, frame, steer, wheels[4], links[12];
	hull.m_parent = &root; frame.m_parent = &hull; steer.m_parent = &frame;
	hull.m_transformLocal.translate = {0, 0, 4};
	frame.m_transformLocal.translate = {10, 0, 0};
	frame.m_transformLocal.scale = 2;
	//a quarter turn about z keeps heights and maps x to y
	steer.m_transformLocal.rotate.cr[0][0] = 0; steer.m_transformLocal.rotate.cr[0][1] = -1;
	steer.m_transformLocal.rotate.cr[1][0] = 1; steer.m_transformLocal.rotate.cr[1][1] = 0;
	const char* names[4] = {"WheelFL", "WheelFR", "WheelRL", "WheelRR"};
	float wheelZ[4] = {17, 17, 15, 15};
	for (int w = 0; w < 4; w++) {
		wheels[w].name = names[w];
		wheels[w].m_parent = w < 2 ? &steer : &frame;
		wheels[w].m_transformLocal.translate = {0, 0, wheelZ[w]};
		s_wheels[w] = &wheels[w];
	}
	Config config;
	config.wheelRadF = 30; config.wheelRadR = 28;
	config.dynamicsFrontDistance = 90; config.dynamicsRearDistance = 90;
	//root z of an empty is 4 + 2 * local, less its radius
	float ground = ((4 + 34 - 30) * 2 + (4 + 30 - 28) * 2) / 4.0f;
	TrackBelt::Vector loop[12] = {{-100, 50, 0}, {100, 50, 0}, {130, 50, 30}, {140, 50, 60}, {130, 50, 90}, {100, 50, 100},
		{-100, 50, 100}, {-130, 50, 90}, {-140, 50, 60}, {-130, 50, 30}, {0, 50, 0}, {50, 50, .001f}};
	NiAVObject* nodes[12];
	NiVector3 rest[12];
	TrackBelt::Vector expected[12];
	for (int i = 0; i < 12; i++) {
		links[i].m_parent = &frame;
		nodes[i] = &links[i];
		rest[i] = {(loop[i].x - 10) / 2, loop[i].y / 2, (loop[i].z - 4) / 2};
		expected[i] = {loop[i].x, loop[i].y, loop[i].z - ground};
	}
	BeltRun run;
	assert(LowerRun((UInt8*)&root, config, nodes, rest, 12, run));
	TrackBelt::Station reference[TrackBelt::kStations];
	assert(TrackBelt::Run(expected, 12, -90, 90, 0, reference) == run.count && run.count == TrackBelt::kStations);
	assert(std::fabs(run.ground - ground) < 1e-5f && run.rear == -90 && run.front == 90);
	for (unsigned i = 0; i < run.count; i++) {
		assert(std::fabs(run.stations[i].point.x - reference[i].point.x) < 1e-3f);
		assert(std::fabs(run.stations[i].point.y - reference[i].point.y) < 1e-3f);
		assert(std::fabs(run.stations[i].point.z - reference[i].point.z) < 1e-3f);
		assert(run.stations[i].sprung == reference[i].sprung);
	}
	BeltRun runs[2] = {run, run};
	runs[1].count = 0;
	LogLowerRun(0x12345678, runs);
	std::printf("adapter log: %s\n", s_logged);
	assert(std::strstr(s_logged, "tracks: 12345678 lower run ground") && std::strstr(s_logged, " R none"));
	assert(std::strstr(s_logged, "L 11 span -90.0..90.0"));
	config.trackBeltThickness = 1.5f;
	assert(LowerRun((UInt8*)&root, config, nodes, rest, 12, run));
	assert(TrackBelt::Run(expected, 12, -90, 90, 1.5f, reference) == run.count);
	for (unsigned i = 0; i < run.count; i++)
		assert(std::fabs(run.stations[i].point.z - reference[i].point.z) < 1e-3f && std::fabs(run.stations[i].point.x - reference[i].point.x) < 1e-3f);
	assert(std::fabs(run.stations[5].point.z - (0 - ground - 1.5f)) < 1e-3f);
	config.trackBeltThickness = 0;
	links[3].m_parent = &hull;
	assert(!LowerRun((UInt8*)&root, config, nodes, rest, 12, run) && !run.count);
	links[3].m_parent = &frame;
	frame.m_transformLocal.scale = std::numeric_limits<float>::quiet_NaN();
	assert(!LowerRun((UInt8*)&root, config, nodes, rest, 12, run));
	frame.m_transformLocal.scale = 2;
	NiAVObject stranger;
	for (int i = 0; i < 12; i++) links[i].m_parent = &stranger;
	assert(!LowerRun((UInt8*)&root, config, nodes, rest, 12, run));
	for (int i = 0; i < 12; i++) links[i].m_parent = &frame;
	for (NiAVObject*& wheel : s_wheels) wheel = nullptr;
	assert(!LowerRun((UInt8*)&root, config, nodes, rest, 12, run));
	s_wheels[2] = &wheels[2];
	assert(LowerRun((UInt8*)&root, config, nodes, rest, 12, run) && std::fabs(run.ground - (4 + 30 - 28)) < 1e-5f);
	assert(!LowerRun((UInt8*)&root, config, nodes, rest, 0, run) && !LowerRun(nullptr, config, nodes, rest, 12, run));
	std::puts("PASS: adapter maps links through a scaled parent chain and steered wheel empties onto the support rest plane, log line and gates");
}
'''


def adapter_check():
    source = (root / 'drivables/TrackLowerRun.cpp').read_text()
    start = source.index('static bool ToRoot(')
    end = source.rindex('}')
    adapter = source[start:end]
    with tempfile.TemporaryDirectory(prefix='track-belt-adapter-') as folder:
        path = Path(folder) / 'adapter.cpp'
        binary = Path(folder) / 'adapter'
        path.write_text('#include <cstdarg>\n' + ADAPTER.replace('@adapter@', adapter))
        subprocess.run(['g++', '-std=c++17', '-O1', '-ftrivial-auto-var-init=pattern', '-fsanitize=address,undefined',
                        '-fno-omit-frame-pointer', '-I', str(root), str(path), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()
