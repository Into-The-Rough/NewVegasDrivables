"""A passenger sees out of its own ride: lines from a seated eye walked over the jeep's open tub and the DeSoto's closed cab,
the ride's shown triangles read the way SeatSight's pick reads them (lost panes hidden, every whole pane by its glass bit),
the window decided by SeatFirePolicy::Through, then the runtime wiring that seals a closed cab's passengers."""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))

import numpy as np

import validate_jeep_army as jeep

failures = []

DRIVER = r'''
#include "drivables/SeatFirePolicy.h"
#include <cstdio>
#include <cmath>
using namespace Drivables::SeatFirePolicy;
static float Read(const char* text) { return text[0] == 'i' ? INFINITY : (float)atof(text); }
int main()
{
	char solid[32], pane[32], other[32];
	unsigned bit = 0, breaks = 0;
	float range = 0;
	while (scanf("%31s %31s %31s %u %f %u", solid, pane, other, &bit, &range, &breaks) == 6) {
		Shell shell;
		shell.solid = Read(solid);
		shell.pane = Read(pane);
		shell.otherPane = Read(other);
		shell.paneBit = (uint8_t)bit;
		printf("%s\n", Name(Through(shell, range, breaks != 0)));
	}
	return 0;
}
'''


def check(ok, message):
	if not ok:
		failures.append(message)


def squash(text):
	return re.sub(r'\s+', '', text)


def block(source, signature):
	start = source.index(signature)
	brace = source.index('{', start)
	end, depth = brace + 1, 1
	while depth:
		depth += (source[end] == '{') - (source[end] == '}')
		end += 1
	return source[start:end]


def glass_bits():
	header = (ROOT / 'drivables/VehicleGlass.h').read_text()
	values = dict(re.findall(r'\b(k\w+) = (\d+),', header))
	return {name: int(values[bit]) for name, bit in re.findall(r'\{"(\w+)", (k\w+)\}', header)}


def crossings(tris, origin, direction):
	a, e1, e2 = tris[:, 0], tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0]
	h = np.cross(direction, e2)
	det = np.einsum('ij,ij->i', e1, h)
	ok = np.abs(det) > 1e-9
	inv = np.where(ok, 1 / np.where(ok, det, 1), 0)
	s = origin - a
	u = np.einsum('ij,ij->i', s, h) * inv
	q = np.cross(s, e1)
	v = (q @ direction) * inv
	t = np.einsum('ij,ij->i', e2, q) * inv
	return t[ok & (u >= -1e-6) & (v >= -1e-6) & (u + v <= 1 + 1e-6) & (t >= 0)]


class Ride:
	def __init__(self, path, bits):
		root = jeep.load(jeep.MESHES / path).roots[0]
		self.shapes = jeep.visible_triangles(root)
		self.bits = bits

	def shell(self, eye, target, lost=()):
		"""what SeatSight reads off one pick: nearest solid, nearest whole pane, nearest pane of another bit"""
		origin = np.array(eye, dtype=float)
		way = np.array(target, dtype=float) - origin
		span = float(np.linalg.norm(way))
		way /= span
		solid, pane, bit, names = np.inf, np.inf, 0, {}
		hits = []
		for name, tris in self.shapes:
			if name in lost:
				continue
			t = crossings(tris, origin, way)
			if not t.size:
				continue
			near = float(t.min())
			if name in self.bits:
				hits.append((near, self.bits[name]))
				if near < pane:
					pane, bit, names['pane'] = near, self.bits[name], name
			elif near < solid:
				solid, names['solid'] = near, name
		other = min((d for d, b in hits if b != bit), default=np.inf)
		return solid, pane, other, bit, span, names


def text(value):
	return 'inf' if not np.isfinite(value) else f'{value:.4f}'


def run(binary, label, ride, cases):
	rows = [ride.shell(c['eye'], c['target'], c.get('lost', ())) for c in cases]
	lines = [f"{text(s)} {text(p)} {text(o)} {b} {span:.4f} {0 if c.get('fixed') else 1}"
		for (s, p, o, b, span, _), c in zip(rows, cases)]
	out = subprocess.run([str(binary)], input='\n'.join(lines) + '\n', capture_output=True, text=True, check=True)
	for case, row, window in zip(cases, rows, out.stdout.split('\n')):
		solid, pane, other, bit, span, names = row
		print(f"{label} {case['name']}: {window} (solid {text(solid)} {names.get('solid', '-')}, pane {text(pane)} "
			f"{names.get('pane', '-')} bit {bit}, other pane {text(other)}, target {span:.0f})")
		expect = case['expect']
		check(window in expect if isinstance(expect, tuple) else window == expect,
			f"{label} {case['name']}: {window}, expected {expect}")
		if 'pane' in case:
			check(names.get('pane') == case['pane'], f"{label} {case['name']}: smashes {names.get('pane')}, expected {case['pane']}")


def desoto_cases():
	#a seated neck over each cushion: the front bench tops at 44, its back at 83
	front_right, rear_left = (0.0, -28.0, 92.0), (-70.0, 28.0, 92.0)
	far = 1500.0
	return [
		{'name': 'front right out of its own door pane', 'eye': front_right, 'target': (0, -far, 80),
			'expect': 'its own pane', 'pane': 'DeSotoGlass_DoorFR'},
		{'name': 'front right out of its own pane, already lost', 'eye': front_right, 'target': (0, -far, 80),
			'lost': ('DeSotoGlass_DoorFR',), 'expect': 'clear'},
		{'name': 'front right out of glass that cannot break', 'eye': front_right, 'target': (0, -far, 80),
			'fixed': True, 'expect': 'fixed glass'},
		{'name': 'front right out at a target low beside the car, its own door skin', 'eye': front_right,
			'target': (0, -150, 0), 'expect': 'its own ride'},
		{'name': 'front right across the cab, the driver\'s pane', 'eye': front_right, 'target': (0, far, 92),
			'expect': 'a far pane'},
		{'name': 'front right across the cab, both front panes lost', 'eye': front_right, 'target': (0, far, 92),
			'lost': ('DeSotoGlass_DoorFR', 'DeSotoGlass_DoorFL'), 'expect': 'clear'},
		{'name': 'front right straight up, the roof', 'eye': front_right, 'target': (0, -28, far), 'expect': 'its own ride'},
		{'name': 'rear left out of its own pane', 'eye': rear_left, 'target': (-70, far, 85), 'expect': 'its own pane',
			'pane': 'DeSotoGlass_RearLeft'},
		{'name': 'rear left forward through the front door\'s pane, not its own', 'eye': rear_left,
			'target': (far, 900, 92), 'expect': 'a far pane'},
	]


def jeep_cases():
	#a seated neck ahead of each seat back, the pads top out at 102 and the frames at 104
	front, rear_right = (-55.0, -36.0, 98.0), (-110.0, -20.5, 106.0)
	far = 1500.0
	return [
		{'name': 'front passenger out to its side over the tub, an open cab', 'eye': front, 'target': (-55, -far, 90),
			'expect': 'clear'},
		{'name': 'front passenger at a target low beside the jeep, out through the door cut-out', 'eye': front,
			'target': (-55, -200, 0), 'expect': 'clear'},
		{'name': 'front passenger down past its own knees, the tub floor', 'eye': front, 'target': (-30, -60, 0),
			'expect': 'its own ride'},
		{'name': 'front passenger ahead, the screen or its frame', 'eye': front, 'target': (far, -36, 98),
			'expect': ('its own pane', 'a far pane', 'its own ride')},
		{'name': 'rear right out to its side', 'eye': rear_right, 'target': (-114, -far, 95), 'expect': 'clear'},
		{'name': 'rear right straight back, the spare tyre', 'eye': rear_right, 'target': (-far, -20.5, 100),
			'expect': 'its own ride'},
		{'name': 'rear right back over the tyre', 'eye': rear_right, 'target': (-far, -20.5, 300), 'expect': 'clear'},
	]


def wiring():
	seal = squash(block(read('drivables/SeatedBody.cpp'), 'static void Seal(Pose& pose, Actor* actor'))
	assert 'boolsealed=ghosted&&owned&&hull&&SealedCab::SealOccupant(actor,vehicle,pose.seat);' in seal, \
		'a closed cab seals a passenger it hides the way it seals its driver'
	assert 'if(!sealed&&pose.sealed)SealedCab::UnsealOccupant(actor->refID,' in seal
	update = squash(block(read('drivables/SeatedBody.cpp'), 'void Update(Pose& pose, Actor* actor'))
	assert update.index('pose.guard.ApplyProtection(actor,ghosted);') < update.index('Seal(pose,actor,vehicle,ghosted);')
	suspend = squash(block(read('drivables/SeatedBody.cpp'), 'void Suspend(Pose& pose, Actor* actor)'))
	assert suspend.startswith('voidSuspend(Pose&pose,Actor*actor){if(pose.sealed)SealedCab::UnsealOccupant(pose.guard.RefID(),'), \
		'a passenger leaving its seat for good or for a save is unsealed first'
	assert 'Suspend(pose,living?actor:nullptr);' in squash(block(read('drivables/SeatedBody.cpp'), 'void End(Pose& pose'))
	assert 'BodyOf(state).seat=slot+1;' in squash(read('drivables/SeatOccupancy.cpp'))
	assert 'kRiderPivotName' in block(read('drivables/SeatedBody.cpp'), 'bool NeckInSeat(Actor* actor'), \
		'the eye is read under the seat pivot, one scene update with it'

	cab = read('drivables/SealedCab.cpp')
	target = squash(block(cab, 'static bool __fastcall TargetGhost(Actor* target)'))
	assert 's_registry.Slot(target->refID)' in target and 's_crew' not in target, \
		'a passenger parked above its ride is never offered to detection, the engine would aim at its capsule'
	for signature in ['static bool __fastcall MeleeTargetGhost(', 'static bool __fastcall CombatGhost(',
			'static void __fastcall HitMeHook(', 'static bool __fastcall HitMagic(', 'void ShotContact(', 'bool RayContact(']:
		body = squash(block(cab, signature))
		assert 'SealedVehicle(' in body and 's_registry.VehicleFor' not in body, f'{signature} routes passengers like the driver'
	hit_magic = squash(block(cab, 'static bool __fastcall HitMagic('))
	assert ('booladmitted=vehicleID&&mainThread&&projectile&&AdmitShot(target,projectile);'
		'if(ShieldsHitMagic(vehicleID!=0,mainThread,admitted)){if(out)*out=0;') in hit_magic
	hooks = squash(block(cab, 'void InitHooks(UInt32 mainThreadId)'))
	assert 'kHitMagicBytes[8]={0x8B,0x90,0xD8,0x03,0x00,0x00,0xFF,0xD2}' in hooks
	assert 'WriteRelCall(kHitMagicSite,(UInt32)HitMagic);SafeWriteBuf(kHitMagicSite+5,(void*)kHitMagicNops,sizeof(kHitMagicNops));' in hooks
	sealed = squash(block(cab, 'static UInt32 SealedVehicle(UInt32 occupantID)'))
	assert ('if(UInt32vehicle=s_registry.VehicleFor(occupantID))returnvehicle;'
		'if(UInt32vehicle=s_crew.VehicleFor(occupantID))returnvehicle;'
		'returns_targets.VehicleFor(occupantID);') in sealed
	occupant = squash(block(cab, 'bool SealOccupant(Actor* occupant'))
	assert 's_crew.Seal(occupant->refID,vehicle->refID,false)' in occupant and 'SinkIntact()' in occupant
	assert 's_crew.Reset();' in squash(block(cab, 'void Reset()'))
	assert 's_targets.Reset();' in squash(block(cab, 'void Reset()'))

	passengers = squash(read('drivables/NpcPassengers.cpp'))
	assert 'returnSeatedBodyPolicy::Seats(HasExposedRider(cfg),HasEnclosedCabin(cfg));' in passengers, \
		'a closed car seats a passenger body'
	assert 'returnSeatOccupancy::SeatAuthored(cfg,slot,seat)&&!seat.skeleton[0]&&!seat.enclosed;' in passengers, \
		'enclosed and creature seats stay excluded'

	corpse = squash(block(read('drivables/SeatedCorpse.cpp'), 'Corpse Step(Actor* body, TESObjectREFR* vehicle'))
	assert corpse.index('Publish(h->vehicleID,h->actorID);') < corpse.index('boollimp=Limp(pelvis)&&Limp(chest);'), \
		'a body dying in a closed hull is free of the hull\'s contacts before its ragdoll is held'


def read(path):
	return (ROOT / path).read_text(encoding='utf-8-sig')


def main():
	bits = glass_bits()
	with tempfile.TemporaryDirectory(prefix='seat-window-') as tmp:
		source = Path(tmp) / 'window.cpp'
		binary = Path(tmp) / 'window'
		source.write_text(DRIVER)
		subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT),
			str(source), '-o', str(binary)], check=True)
		run(binary, 'desoto', Ride('desoto/desoto_onebody.nif', bits), desoto_cases())
		run(binary, 'jeep', Ride('jeep_army/jeep_army_onebody.nif', bits), jeep_cases())
	wiring()
	for failure in failures:
		print('FAIL', failure)
	if failures:
		sys.exit(1)
	print('PASS seat window: open tub and closed cab lines, own pane, far pane, fixed glass, body, sealed passengers')


if __name__ == '__main__':
	main()
