"""Horse lanterns: who carries one, which four cast light, where it hangs on the horse's own skeleton, and the wiring."""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))


def squash(text):
	return re.sub(r'\s+', '', text)


POLICY = r'''
#include <cassert>
#include <cstdio>
#include <cmath>
#include <initializer_list>
#include "drivables/HorseLanternPolicy.h"
using namespace Drivables::HorseLanternPolicy;
int main()
{
	Horse rider; rider.dark = rider.present = rider.npcRider = true;
	assert(Carries(rider, {true, false}) && !Carries(rider, {false, true}));
	rider.dark = false; assert(!Carries(rider, {true, true}));
	rider.dark = true; rider.present = false; assert(!Carries(rider, {true, true}));
	Horse own; own.dark = own.present = own.owned = own.tack = true;
	assert(Carries(own, {false, true}) && !Carries(own, {true, false}));
	own.tack = false; assert(!Carries(own, {true, true}));
	own.tack = true; own.owned = false; assert(!Carries(own, {true, true}));
	Horse wild; wild.dark = wild.present = true;
	assert(!Carries(wild, {true, true}));
	//a rider on the player's own horse is a rider
	own.owned = true; own.npcRider = true; assert(Carries(own, {true, false}) && !Carries(own, {false, true}));

	float distance[8] = {900, -1, 100, 400, 2500, 50, -1, 1600};
	unsigned lit[kLights];
	assert(kLights == 4 && Nearest(distance, 8, lit, kLights) == 4);
	assert(lit[0] == 5 && lit[1] == 2 && lit[2] == 3 && lit[3] == 0);
	float few[3] = {-1, 30, 10};
	assert(Nearest(few, 3, lit, kLights) == 2 && lit[0] == 2 && lit[1] == 1);
	float none[2] = {-1, -1};
	assert(Nearest(none, 2, lit, kLights) == 0 && Nearest(few, 0, lit, kLights) == 0);
	float tie[5] = {5, 5, 5, 5, 5};
	assert(Nearest(tie, 5, lit, kLights) == 4);
	//a still handle: the lantern comes to hang plumb whatever it started as
	const Vec down{0, 0, -1}, left{-1, 0, 0}, ahead{0, 1, 0};
	auto near = [](float a, float b, float e) { return std::fabs(a - b) <= e; };
	auto length = [](const Vec& v) { return std::sqrt(Dot(v, v)); };
	Swing swing;
	Vec reach;
	for (unsigned i = 0; i < 600; ++i) reach = Step(swing, {10, 20, 80}, down, left, ahead, 14.4f, 1.0f / 60);
	assert(near(reach.z, -1, 1e-3f) && near(length(reach), 1, 1e-4f) && near(length(swing.bob - swing.pivot), 14.4f, 1e-2f));
	//the horse pulls away: the lantern lags back only as far as the chest lets it, then swings ahead as the horse halts
	float back = 0, fore = 0, speed = 0, y = 20;
	for (unsigned i = 0; i < 120; ++i) {
		speed += 600.0f / 60; y += speed / 60;
		reach = Step(swing, {10, y, 80}, down, left, ahead, 14.4f, 1.0f / 60);
		back = std::fmin(back, reach.y / -reach.z);
	}
	assert(back < -0.05f && back >= -kBack - 1e-3f);
	for (unsigned i = 0; i < 240; ++i) {
		speed = std::fmax(0.0f, speed - 2400.0f / 60); y += speed / 60;
		reach = Step(swing, {10, y, 80}, down, left, ahead, 14.4f, 1.0f / 60);
		fore = std::fmax(fore, reach.y / -reach.z);
		assert(near(length(reach), 1, 1e-4f) && reach.z < 0);
	}
	assert(fore > 0.3f && fore <= kAhead + 1e-3f);
	//a sideways shake stays inside the side limit, and the swing dies away afterwards
	float side = 0;
	for (unsigned i = 0; i < 240; ++i) {
		reach = Step(swing, {10 + 40 * std::sin(i * 0.4f), y, 80}, down, left, ahead, 14.4f, 1.0f / 60);
		side = std::fmax(side, std::fabs(reach.x / reach.z));
	}
	assert(side > 0.2f && side <= kAside + 1e-3f);
	for (unsigned i = 0; i < 900; ++i) reach = Step(swing, {10, y, 80}, down, left, ahead, 14.4f, 1.0f / 60);
	assert(near(reach.z, -1, 2e-3f));
	//a horse standing nose down a slope: the lantern hangs to the world's down, not the horse's
	Vec dipDown{0, -0.342f, -0.940f}, dipAhead{0, 0.940f, -0.342f};
	Swing slope;
	for (unsigned i = 0; i < 900; ++i) reach = Step(slope, {0, 0, 80}, dipDown, left, dipAhead, 14.4f, 1.0f / 60);
	assert(near(reach.z, -1, 2e-3f));
	//nose up the slope it comes to rest against the chest
	Vec riseDown{0, 0.342f, -0.940f}, riseAhead{0, 0.940f, 0.342f};
	slope = Swing();
	for (unsigned i = 0; i < 900; ++i) reach = Step(slope, {0, 0, 80}, riseDown, left, riseAhead, 14.4f, 1.0f / 60);
	assert(near(Dot(reach, riseAhead) / Dot(reach, riseDown), -kBack, 1e-3f) && near(reach.x, 0, 1e-3f));
	//a teleport hangs it afresh, bad frames and bad input never break it
	reach = Step(swing, {50000, y, 80}, down, left, ahead, 14.4f, 1.0f / 60);
	assert(near(reach.z, -1, 1e-3f) && near(length(swing.bob - swing.pivot), 14.4f, 1e-2f));
	for (float dt : {0.0f, -1.0f, 10.0f, NAN, INFINITY}) {
		reach = Step(swing, {50000, y, 80}, down, left, ahead, 14.4f, dt);
		assert(Finite(reach) && near(length(reach), 1, 1e-4f) && Finite(swing.bob) && Finite(swing.velocity));
	}
	reach = Step(swing, {NAN, 0, 0}, down, left, ahead, 14.4f, 1.0f / 60);
	assert(near(reach.z, -1, 1e-6f) && !swing.live);
	reach = Step(swing, {0, 0, 0}, down, left, ahead, 0, 1.0f / 60);
	assert(near(reach.z, -1, 1e-6f) && !swing.live);

	//hung plumb under an unturned parent the lantern stands upright facing ahead with its handle on the pivot
	const float unturned[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
	Pose pose = Hang(unturned, {0, 0, 0}, 1, {3, 4, 50}, down, ahead, left, 22.4f);
	assert(near(pose.rotate[1][0], 1, 1e-5f) && near(pose.rotate[0][1], -1, 1e-5f) && near(pose.rotate[2][2], 1, 1e-5f));
	assert(near(pose.translate.x, 3, 1e-4f) && near(pose.translate.y, 4, 1e-4f) && near(pose.translate.z, 50 - 22.4f, 1e-4f));
	//under a turned, scaled parent the handle still lands on the pivot and the axis lies along the swing
	const float turned[3][3] = {{0, 0, 1}, {-1, 0, 0}, {0, -1, 0}};
	Vec lean = Unit({0.3f, 0.2f, -1}, down), origin{7, -2, 30};
	pose = Hang(turned, origin, 2, {9, 5, 60}, lean, ahead, left, 44.8f);
	auto world = [&](const Vec& v) {
		return Vec{turned[0][0] * v.x + turned[0][1] * v.y + turned[0][2] * v.z, turned[1][0] * v.x + turned[1][1] * v.y + turned[1][2] * v.z,
			turned[2][0] * v.x + turned[2][1] * v.y + turned[2][2] * v.z};
	};
	Vec axis = world({pose.rotate[0][2], pose.rotate[1][2], pose.rotate[2][2]});
	assert(near(Dot(axis, lean), -1, 1e-4f));
	Vec foot = origin + world(pose.translate) * 2.0f;
	Vec handle = foot + axis * 44.8f;
	assert(near(handle.x, 9, 1e-3f) && near(handle.y, 5, 1e-3f) && near(handle.z, 60, 1e-3f));
	for (unsigned i = 0; i < 3; ++i)
		for (unsigned j = 0; j < 3; ++j) {
			float dot = pose.rotate[0][i] * pose.rotate[0][j] + pose.rotate[1][i] * pose.rotate[1][j] + pose.rotate[2][i] * pose.rotate[2][j];
			assert(near(dot, i == j ? 1 : 0, 1e-4f));
		}
	//a still flame stays near its steady light and is never still, two lanterns never flicker as one
	Flame calm, other, shaken;
	float low = 9, high = 0, mean = 0, apart = 0, last = 0, moved = 0;
	for (unsigned i = 0; i < 3600; ++i) {
		float a = Flicker(calm, 0.4f, 0, 1.0f / 60), b = Flicker(other, 3.1f, 0, 1.0f / 60);
		low = std::fmin(low, a); high = std::fmax(high, a); mean += a / 3600;
		apart = std::fmax(apart, std::fabs(a - b));
		if (i) moved = std::fmax(moved, std::fabs(a - last));
		//no frame jumps far, a flame is not a strobe
		assert(!i || std::fabs(a - last) < 0.06f);
		last = a;
	}
	assert(low >= kFlameFloor && high <= kFlameCeiling && high - low > 0.12f && near(mean, 1, 0.06f) && apart > 0.1f && moved > 0.002f);
	//a lantern thrown about gutters, and recovers once it hangs still
	float rough = 0;
	for (unsigned i = 0; i < 600; ++i) rough += Flicker(shaken, 0.4f, 6.0f, 1.0f / 60) / 600;
	assert(rough < mean - 0.12f && rough >= kFlameFloor);
	float settled = 0;
	for (unsigned i = 0; i < 600; ++i) settled = Flicker(shaken, 0.4f, 0, 1.0f / 60);
	assert(shaken.gutter < 0.01f && settled > kFlameFloor);
	for (float bad : {0.0f, -1.0f, 10.0f, NAN, INFINITY})
		for (float swing : {0.0f, -3.0f, NAN, INFINITY, 1e9f}) {
			float light = Flicker(shaken, bad, swing, bad);
			assert(std::isfinite(light) && light >= kFlameFloor && light <= kFlameCeiling && std::isfinite(shaken.clock) && std::isfinite(shaken.gutter));
		}
	puts("horse lantern policy: carriers, the nearest four, the swing, the hang and the flame passed");
}
'''


def policy(tmp):
	source = Path(tmp) / 'policy.cpp'
	source.write_text(POLICY, encoding='utf-8')
	for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined']):
		binary = Path(tmp) / 'policy'
		subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-I', str(ROOT), *flags, str(source),
			'-o', str(binary)], check=True)
		subprocess.run([str(binary)], check=True)


def placement():
	import numpy as np
	from pyffi.formats.nif import NifFormat as N
	from build_alien_craft import load
	from build_horse_harness import bind_pose, bone_transforms, matrix
	import build_horse_lantern_strap as strap
	runtime = (ROOT / 'drivables/HorseLantern.cpp').read_text(encoding='utf-8')
	table = runtime[runtime.index('kHandleShares[] = {'):runtime.index('kShares =')]
	shares = [(name, float(weight), np.array([float(x), float(y), float(z)])) for name, weight, x, y, z in re.findall(
		r'\{"([^"]+)", ([\d.]+)f, \{(-?[\d.]+)f, (-?[\d.]+)f, (-?[\d.]+)f\}\}', table)]
	assert len(shares) == 4 and abs(sum(weight for _, weight, _ in shares) - 1) < 1e-3
	parent = re.search(r'kBone = "([^"]+)"', runtime).group(1)
	assert parent == shares[0][0], 'the lantern hangs under the bone that carries most of the ring'
	made = strap.plan()
	for name in strap.TARGETS:
		path = strap.HORSE / name
		at, rows = strap.handle(path, made['pivot'], made['blend'], made['heading'])
		#the handle hangs from the breast, a little under where it first hung
		assert abs(at[0]) < 0.1 and 56 < at[1] < 60 and 73 < at[2] < 77, (name, at)
		assert [row[0] for row in rows] == [share[0] for share in shares], (name, rows)
		for (bone, weight, local), (_, expect, coded) in zip(rows, shares):
			assert abs(weight - expect) < 1e-3 and np.abs(local - coded).max() < 0.02, (name, bone, weight, local)
		data = load(path)
		root = data.roots[0]
		bones = bone_transforms(root)
		#blended through the game's own skinning rule the coded table lands on the same point
		blended = np.zeros(3)
		for bone, weight, local in shares:
			m, origin = matrix(bones[bone][1])
			blended += weight * (local @ m + origin)
		assert np.abs(blended - at).max() < 0.03, (name, blended, at)
		m, _ = matrix(bones[parent][1])
		#the parent bone's axes run down, left and ahead, as the swing's limits take them
		assert np.allclose(m.T, [[0, -1, 0], [0, 0, 1], [-1, 0, 0]], atol=.06), (name, m.T)
		shape = next((s for s in root.tree() if isinstance(s, N.NiTriBasedGeom) and s.name == b'LanternStrap'), None)
		assert shape is not None and shape.flags & 1, (name, 'the strap ships hidden')
		points, _ = bind_pose(shape, bones)
		ring = np.linalg.norm(points - at, axis=1).min()
		assert ring < 1.2, (name, 'the handle sits in the ring', ring)
		assert all(s.flags & 1 == 0 for s in root.tree() if isinstance(s, N.NiTriBasedGeom) and s.name == b'Horse Body')
	model = re.search(r'kModel = "([^"]+)"', runtime).group(1).replace('\\\\', '\\')
	assert model.lower() == 'clutter\\graves\\gravelantern.nif'


def wiring():
	runtime = squash((ROOT / 'drivables/HorseLantern.cpp').read_text(encoding='utf-8'))
	assert 'returnCarries(state,{s_cfgGlobal.riderLanterns,s_cfgGlobal.horseLantern});' in runtime
	assert 'state.dark=AutomaticHeadlightsWanted(horse);' in runtime
	assert 'state.npcRider=rider&&rider!=player->refID;' in runtime
	assert 'if(lantern.model->m_parent==bone)return;' in runtime, 'a lantern is hung once on a bone'
	assert 'ShowStrap(lantern.horse,true);for(unsignedi=0;i<kShares;++i)Hold(lantern.bones[i],bones[i]);' in runtime, 'a hung lantern shows its strap and holds its bones'
	assert 'if(node)InterlockedIncrement((volatileLONG*)&node->m_uiRefCount);if(slot&&!InterlockedDecrement((volatileLONG*)&slot->m_uiRefCount))slot->Free();slot=node;' in runtime, 'a held bone takes a reference before the old one is released'
	assert 'ShowStrap(lantern.horse,false);for(NiNode*&bone:lantern.bones)Hold(bone,nullptr);' in runtime, 'a dropped lantern releases its bones'
	assert 'staticvoidDrop(Lantern&lantern){ShowStrap(lantern.horse,false);' in runtime, 'the strap goes with the lantern'
	assert 'pivot=pivot+skinned*kHandleShares[i].weight;' in runtime
	assert 'unsignedcount=Nearest(distance2,kCapacity,lit,kLights);' in runtime
	assert 'if(i>=count){PlaceStandaloneLight(s_lights[i],nullptr);continue;}' in runtime, 'a light with no lantern is off'
	assert 'Vecdown=out(1,0,0),left=out(0,1,0),ahead=out(0,0,1);' in runtime
	assert 'if(!lantern.model->m_parent)continue;Sway(lantern,dt);' in runtime, 'only a hung lantern swings'
	assert 'constexprUInt32kLightForm=0x000E0C;' in runtime
	assert 's_lights[i]->fadeValue=s_fade*s_lanterns[lit[i]].glow;PlaceStandaloneLight(s_lights[i],&s_lanterns[lit[i]].flame);' in runtime, 'a lit lantern flickers'
	assert 'lantern.glow=Flicker(lantern.fire,' in runtime and 'lantern.reach=reach;' in runtime
	head = squash((ROOT / 'drivables/HeadlightRuntime.cpp').read_text(encoding='utf-8'))
	assert 'voidPlaceStandaloneLight(NiPointLight*point,constNiVector3*world)' in head
	core = squash((ROOT / 'Drivables.cpp').read_text(encoding='utf-8'))
	assert 'HorseAppearance::Update();HorseLantern::Update(' in core
	presence = squash((ROOT / 'drivables/HorsePresence.cpp').read_text(encoding='utf-8'))
	assert 'HorseStandingGround::Reset();HorseLantern::Reset();' in presence
	project = (ROOT / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')
	for name in ('drivables\\HorseLantern.cpp', 'drivables\\HorseLantern.h', 'drivables\\HorseLanternPolicy.h'):
		assert name in project, name
	ini = (ROOT / 'config/NewVegasDrivables.ini').read_text(encoding='utf-8')
	assert '\nbRiderLanterns=1\n' in ini and '\nbHorseLantern=1\n' in ini
	menu = (ROOT / 'drivables/ConfigMenu.cpp').read_text(encoding='utf-8')
	assert '&Config::horseLantern, "Horses", "bHorseLantern")' in menu and '&Config::riderLanterns, "Horses", "bRiderLanterns")' in menu
	import json
	import struct
	manifest = (ROOT / 'tools/esp_manifest.json').read_text(encoding='utf-8')
	at = manifest.index('"form_id": "01000E0C"')
	record = manifest[manifest.rindex('{', 0, manifest.rindex('"signature"', 0, at)):manifest.index('"editor_id"', at) + 40]
	assert '"signature": "LIGH"' in record and 'DrvLanternLight' in record
	data = bytes.fromhex(re.search(r'"type": "DATA",\s*"hex": "([0-9a-f]+)"', record).group(1))
	time, radius, red, green, blue = struct.unpack_from('<iI3B', data)
	assert time == -1 and 300 <= radius <= 600 and red > green > blue, (radius, red, green, blue)


def main():
	with tempfile.TemporaryDirectory(prefix='horse-lantern-') as tmp:
		policy(tmp)
	placement()
	wiring()
	print('horse lantern: policy, placement on every horse skeleton and wiring passed')


if __name__ == '__main__':
	if os.environ.get('PYTHONHASHSEED') != '0':
		os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))
	main()
