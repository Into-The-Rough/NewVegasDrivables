"""The saddle gun: the maths that stands a holstered rifle at the saddle, where that is on the horse's own model, and the wiring."""
import math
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
#include "drivables/HorseSaddleGunPolicy.h"
using namespace HorseSaddleGunPolicy;
static bool near(float a, float b, float e) { return std::fabs(a - b) <= e; }
static void apply(const Frame& f, const float p[3], float out[3])
{
	for (unsigned r = 0; r < 3; ++r) out[r] = f.translate[r] + (f.rotate[r][0] * p[0] + f.rotate[r][1] * p[1] + f.rotate[r][2] * p[2]) * f.scale;
}
static Frame turned(float yaw, float pitch, float x, float y, float z, float scale)
{
	Frame f;
	float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
	const float m[3][3] = {{cy, -sy * cp, sy * sp}, {sy, cy * cp, -cy * sp}, {0, sp, cp}};
	for (unsigned r = 0; r < 3; ++r)
		for (unsigned c = 0; c < 3; ++c) f.rotate[r][c] = m[r][c];
	f.translate[0] = x; f.translate[1] = y; f.translate[2] = z; f.scale = scale;
	return f;
}
static void orthonormal(const float m[3][3])
{
	for (unsigned i = 0; i < 3; ++i)
		for (unsigned j = 0; j < 3; ++j) {
			float dot = m[0][i] * m[0][j] + m[1][i] * m[1][j] + m[2][i] * m[2][j];
			assert(near(dot, i == j ? 1 : 0, 1e-4f));
		}
	float det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
		+ m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
	assert(near(det, 1, 1e-4f));
}
int main()
{
	//the gun leaves the back at once when asked and takes a quarter second either way
	float weight = 0;
	for (unsigned i = 0; i < 14; ++i) weight = Ease(weight, true, 1.0f / 60);
	assert(weight > 0.9f && weight < 1);
	weight = Ease(weight, true, 1.0f / 60); weight = Ease(weight, true, 1.0f / 60);
	assert(weight == 1);
	for (unsigned i = 0; i < 16; ++i) weight = Ease(weight, false, 1.0f / 60);
	assert(weight == 0);
	for (float dt : {0.0f, -1.0f, NAN, INFINITY}) assert(Ease(0.4f, true, dt) == 0.4f || dt == INFINITY);
	assert(Ease(NAN, true, 0.01f) > 0 && Ease(0.5f, true, 50.0f) <= 1 && Ease(0.5f, false, 50.0f) >= 0);

	//at rest the muzzle points back and down, the top up, in a right-handed frame
	float rest[3][3];
	Rest(rest);
	orthonormal(rest);
	assert(rest[1][0] < -0.9f && rest[0][0] < -0.1f && rest[0][1] > 0.9f && near(rest[2][2], 1, 1e-6f));

	//under any saddle and any parent the bone's world place is the saddle's grip point and its axes the saddle's rest
	Frame saddle = turned(0.7f, 0.2f, 120, -40, 300, 1.1f), parent = turned(-1.9f, -0.4f, 118, -30, 330, 0.9f);
	Frame seat = Seat(saddle, parent);
	orthonormal(seat.rotate);
	const float origin[3] = {0, 0, 0};
	float local[3], world[3], want[3];
	apply(seat, origin, local);
	apply(parent, local, world);
	apply(saddle, kGrip, want);
	for (unsigned r = 0; r < 3; ++r) assert(near(world[r], want[r], 1e-2f));
	for (unsigned r = 0; r < 3; ++r)
		for (unsigned c = 0; c < 3; ++c) {
			float composed = parent.rotate[r][0] * seat.rotate[0][c] + parent.rotate[r][1] * seat.rotate[1][c] + parent.rotate[r][2] * seat.rotate[2][c];
			float wanted = saddle.rotate[r][0] * rest[0][c] + saddle.rotate[r][1] * rest[1][c] + saddle.rotate[r][2] * rest[2][c];
			assert(near(composed, wanted, 1e-4f));
		}

	//part of the way is a true rotation between the two, the ends are the ends
	Frame back = turned(2.4f, 1.1f, 18.6f, -9.7f, -6.9f, 1);
	Frame none = Blend(back, seat, 0), all = Blend(back, seat, 1), half = Blend(back, seat, 0.5f);
	assert(Held(none, back) && Held(all, seat) && all.scale == back.scale);
	orthonormal(half.rotate);
	for (unsigned r = 0; r < 3; ++r) assert(near(half.translate[r], (back.translate[r] + seat.translate[r]) / 2, 1e-4f));
	for (float w : {0.01f, 0.25f, 0.75f, 0.99f}) orthonormal(Blend(back, seat, w).rotate);
	//a turn of every kind survives the round trip through a blend with itself
	for (float yaw : {0.0f, 1.0f, 3.1f, -2.0f})
		for (float pitch : {0.0f, 1.5f, 3.0f, -3.1f}) {
			Frame f = turned(yaw, pitch, 0, 0, 0, 1), same = Blend(f, f, 0.5f);
			for (unsigned r = 0; r < 3; ++r)
				for (unsigned c = 0; c < 3; ++c) assert(near(same.rotate[r][c], f.rotate[r][c], 1e-4f));
		}

	//a bone the clips key every frame: the gun goes to the saddle and the keyed pose is always the base
	Carry carry;
	Frame out, keyed = back;
	bool write = false;
	for (unsigned i = 0; i < 30; ++i) {
		keyed.translate[2] = -6.9f + 0.01f * i;
		write = Step(carry, keyed, &seat, true, 1.0f / 60, out);
		assert(write && Held(carry.base, keyed));
	}
	assert(carry.weight == 1 && Held(out, seat));
	//a draw: it eases back to the keyed pose, then stops writing and leaves the bone to the clips
	unsigned writes = 0;
	for (unsigned i = 0; i < 30; ++i) writes += Step(carry, keyed, &seat, false, 1.0f / 60, out);
	assert(writes >= 13 && writes <= 15 && carry.weight == 0 && !carry.wrote);
	assert(!Step(carry, keyed, &seat, false, 1.0f / 60, out));

	//a bone nothing keys: what was there before the first write is kept and put back at the end
	Carry still;
	Frame bone = back;
	for (unsigned i = 0; i < 30; ++i)
		if (Step(still, bone, &seat, true, 1.0f / 60, out)) bone = out;
	assert(Held(bone, seat) && Held(still.base, back));
	for (unsigned i = 0; i < 30; ++i)
		if (Step(still, bone, &seat, false, 1.0f / 60, out)) bone = out;
	assert(Held(bone, back) && !still.wrote && still.weight == 0);
	//the saddle goes away mid ride: the bone is put back at once
	Carry lost;
	bone = back;
	for (unsigned i = 0; i < 30; ++i)
		if (Step(lost, bone, &seat, true, 1.0f / 60, out)) bone = out;
	assert(Step(lost, bone, nullptr, true, 1.0f / 60, out) && Held(out, back) && lost.weight == 0 && !lost.wrote);
	//time that never comes never moves it
	Carry frozen;
	assert(!Step(frozen, back, &seat, true, 0, out) && frozen.weight == 0);
	assert(!Finite(turned(0, 0, NAN, 0, 0, 1)) && !Finite(turned(0, 0, 0, 0, 0, 0)) && Finite(saddle));
	puts("saddle gun policy: the settling, the seat, the blend and the write rule passed");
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


#model units a vanilla rifle reaches behind its grip and ahead of it, the longest of them
BUTT, MUZZLE = 23.5, 62.0
#model units the gun's middle keeps off the coat, its own half thickness and a little air
CLEAR = 2.0


def placement():
	import numpy as np
	from build_alien_craft import load
	from build_horse_harness import HORSE, bind_pose, bone_transforms, matrix

	header = (ROOT / 'drivables/HorseSaddleGunPolicy.h').read_text(encoding='utf-8')
	grip = np.array([float(v) for v in re.search(r'kGrip\[3\] = \{([^}]+)\}', header).group(1).replace('f', '').split(',')])
	dip = float(re.search(r'kDip = ([0-9.]+)f', header).group(1))
	bones = bone_transforms(load(HORSE / 'skeleton.nif').roots[0])
	axes, origin = matrix(bones['DrvHorseSaddle'][1])
	#the saddle node's axes run up, ahead and to the horse's left, as the header says
	assert np.allclose(axes, [[0, 0, 1], [0, 1, 0], [-1, 0, 0]], atol=0.02), axes
	at = origin + grip @ axes
	muzzle = np.array([-math.sin(dip), -math.cos(dip), 0]) @ axes
	top = np.array([math.cos(dip), -math.sin(dip), 0]) @ axes
	#on the horse's right, the muzzle back and down, the top up
	assert at[0] > 20 and muzzle[1] < -0.9 and -0.5 < muzzle[2] < -0.1 and abs(muzzle[0]) < 1e-6 and top[2] > 0.9, (at, muzzle, top)
	for coat in ('', '_black', '_gray', '_gray2', '_palomino', '_white', '_ghoul', '_ghoul2', '_ghoul3'):
		root = load(HORSE / f'horse_creature{coat}.nif').roots[0]
		model = bone_transforms(root)
		assert np.allclose(matrix(model['Bip01 Spine1'][1])[1], matrix(bones['Bip01 Spine1'][1])[1], atol=0.05), coat
		shapes = []

		def walk(node):
			for child in getattr(node, 'children', []) or []:
				if child is None:
					continue
				if type(child).__name__ in ('NiTriShape', 'NiTriStrips'):
					shapes.append(child)
				walk(child)
		walk(root)
		body = bind_pose(next(s for s in shapes if s.name == b'Horse Body'), model)[0]
		for reach in np.linspace(-BUTT, MUZZLE, 18):
			point = at + muzzle * reach
			#the gun lies along the trunk: off the ground, under the saddle's seat, between the breast and the rump
			assert 55 < point[2] < 100 and body[:, 1].min() + 5 < point[1] < body[:, 1].max() - 40, (coat, reach, point)
			near = body[(abs(body[:, 1] - point[1]) < 6) & (abs(body[:, 2] - point[2]) < 6) & (body[:, 0] > 0)]
			assert len(near), (coat, reach)
			gap = point[0] - near[:, 0].max()
			assert CLEAR <= gap < 12, (coat, round(float(reach), 1), round(float(gap), 2))
	print(f'saddle gun placement: grip at {np.round(at, 1)}, clear of the coat on all nine horses from butt to muzzle')


def wiring():
	mount = squash((ROOT / 'drivables/HorseMount.cpp').read_text(encoding='utf-8'))
	apply = mount.index('HorseReinHold::Apply(horse,rider')
	seat = mount.index('HorseSaddleGun::Apply(r.slot,Drivables::MountAbility::SaddleGun(Drivables::s_cur->cfg)?r.saddle:nullptr,rider,riderRoot,', apply)
	assert mount.index('returnr.poseEverActive;', apply) > seat
	assert 'r.active&&!r.suspended&&!r.deathActive&&!r.weaponTransition&&r.mountHold<=0&&r.dismountHold<=0&&r.swingHold<=0);' in mount[seat:seat+300]
	for cleanup in mount.split('HorseReins::Clear(r.slot);')[1:]:
		assert cleanup.index('HorseSaddleGun::Clear(r.slot);') < cleanup.index('r.reinsInHand=false;')
	assert mount.count('HorseReins::Clear(r.slot);') == 2
	for slot, pair in [('s_player.slot', 's_player,pc'), ('r->slot', '*r,rider')]:
		start = mount.index(f'HorseSaddleGun::Tick({slot},dt);')
		stop = mount.index('UpdateRider(', start)
		assert 'Signalseffective=signals;' in mount[start:stop]
		assert mount.startswith(f'UpdateRider({pair},horse,effective,dt);', stop)
	runtime = squash((ROOT / 'drivables/HorseSaddleGun.cpp').read_text(encoding='utf-8'))
	assert 'if(saddle&&Drivables::s_cfgGlobal.horseSaddleGuns&&Slung(rider,riderRoot,bone)){' in runtime
	assert 'if(Step(state.carry,now,placed?&seat:nullptr,stowed,dt,out))Write(bone,out);' in runtime
	assert 'type!=TESObjectWEAP::kWeapType_TwoHandRifle&&type!=TESObjectWEAP::kWeapType_TwoHandAutomatic&&type!=TESObjectWEAP::kWeapType_TwoHandRifleEnergy' in runtime, 'long guns only'
	assert 'if(Under(bone,hand))returnfalse;' in runtime, 'a gun in a hand is the hand\'s'
	assert 'if(state.rider!=rider->refID||state.bone!=bone||state.parent!=bone->m_parent){state.carry=Carry();' in runtime, 'a new bone or a new parent starts afresh'
	assert 'Held(Of(bone->m_transformLocal),state.carry.written))Write(bone,state.carry.base);' in runtime
	project = (ROOT / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')
	for name in ('drivables\\HorseSaddleGun.cpp', 'drivables\\HorseSaddleGun.h', 'drivables\\HorseSaddleGunPolicy.h'):
		assert name in project, name
	ini = (ROOT / 'config/NewVegasDrivables.ini').read_text(encoding='utf-8')
	assert '\nbHorseSaddleGuns=1\n' in ini
	menu = (ROOT / 'drivables/ConfigMenu.cpp').read_text(encoding='utf-8')
	assert '&Config::horseSaddleGuns, "Horses", "bHorseSaddleGuns")' in menu
	keys = (ROOT / 'drivables/ConfigKeys.cpp').read_text(encoding='utf-8')
	assert 'else if (key == "bHorseSaddleGuns") c.horseSaddleGuns = value != 0;' in keys


def main():
	with tempfile.TemporaryDirectory(prefix='saddle-gun-') as tmp:
		policy(tmp)
	placement()
	wiring()
	print('saddle gun: policy, placement on every horse model and wiring passed')


if __name__ == '__main__':
	if os.environ.get('PYTHONHASHSEED') != '0':
		os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))
	main()
