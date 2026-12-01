"""Compile production crowd grounding and behaviour against a sloping landscape fixture."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def function(source, signature):
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def squash(text):
    return re.sub(r'\s+', '', text)


race = (ROOT / 'drivables/RaceCrowd.cpp').read_text()
behaviour = (ROOT / 'drivables/CrowdBehaviour.cpp').read_text()

build = squash(function(race, 'static void Build('))
stand_makes = re.findall(r'tiers\[kStand\]\.push_back\(Make\((.*?)\)\);', build)
road_makes = re.findall(r'tier\.push_back\(Make\((.*?)\)\);', build)
assert len(stand_makes) == 2 and all(m.endswith(',true') for m in stand_makes), stand_makes
assert len(road_makes) == 1 and road_makes[0].endswith(',false,false'), road_makes
assert 's.terrace=terrace;' in squash(function(race, 'static Spectator Make('))
landscape = squash(function(race, 'static bool Landscape('))
assert 'tes->GetTerrainHeight(&point,&z)' in landscape and 'std::isfinite(z)' in landscape
update = squash(function(race, 'void Update('))
think = update.index('CrowdBehaviour::Think(s,scene,dt)')
assert -1 < update.index('scene.ground=Landscape;') < think
assert -1 < update.index('scene.groundReads=kGroundReadsPerFrame;') < think

constants = '\n'.join(line.strip() for line in race.splitlines()
                      if re.match(r'\s*constexpr .*\b(kMaxRise|kGroundChecksPerFrame)\b', line))
strike_height = float(re.search(r'kStrikeHeight = ([0-9.]+)f', behaviour).group(1))
ground_step = float(re.search(r'kGroundStep = ([0-9.]+)f', behaviour).group(1))

api = r'''
#pragma once
#include <cstdint>
#include <cmath>
using UInt8 = uint8_t;
using UInt32 = uint32_t;
struct NiVector3 { float x, y, z; };
'''

fixture = r'''
#include <cassert>
#include <cstdio>
#include <vector>
namespace Drivables {
namespace CrowdFigures {
float Duration(unsigned, Role) { return 1.0f; }
bool HasRole(unsigned, Role) { return false; }
}
namespace OrganicHits {
static unsigned hits = 0;
void Hit(UInt32, float, float, const NiVector3&) { ++hits; }
}
}
using namespace Drivables;
static float Height(float x, float y) { return -336.0f + 0.5f * x - 0.25f * y; }
static bool loaded = true;
static unsigned reads = 0;
static bool Landscape(float x, float y, float& z)
{
	++reads;
	if (!loaded) return false;
	z = Height(x, y);
	return true;
}
static std::vector<Spectator> s_crowd;
static unsigned s_groundCursor = 0;
''' + constants + '\n' + function(race, 'static void Ground(') + r'''
static Spectator Spot(float x, float y, float z, bool terrace)
{
	Spectator s = {};
	s.home = s.position = {x, y, z};
	s.terrace = terrace;
	s.scale = 1.0f;
	s.figure = 0;
	CrowdBehaviour::Start(s, false);
	return s;
}
static CrowdScene Scene(float budget = 1000)
{
	CrowdScene scene;
	scene.ground = Landscape;
	scene.groundReads = (unsigned)budget;
	return scene;
}
static void Threaten(CrowdScene& scene, const Spectator& s)
{
	scene.vehicle = 7;
	scene.vehicleSpeed = 1000.0f;
	scene.vehiclePosition = {s.position.x, s.position.y - 600.0f, s.position.z};
	scene.vehicleDirection = {0, 1.0f, 0};
}
//runs a spectator away and home again, checking it stands on the landscape plus its lift throughout
static void RunAndReturn(Spectator& s, float tolerance)
{
	const float dt = 1.0f / 60.0f;
	CrowdScene scene = Scene();
	Threaten(scene, s);
	CrowdBehaviour::Think(s, scene, dt);
	assert(s.state == CrowdState::Fleeing);
	float lowest = s.position.z, highest = s.position.z;
	bool returned = false;
	for (unsigned frame = 0; frame < 6000 && !(returned && s.state == CrowdState::Watching); ++frame) {
		CrowdScene quiet = Scene();
		CrowdBehaviour::Think(s, quiet, dt);
		returned |= s.state == CrowdState::Returning;
		if (s.state == CrowdState::Fleeing || s.state == CrowdState::Returning) {
			float want = Height(s.position.x, s.position.y) + s.lift;
			assert(std::fabs(s.position.z - want) <= tolerance);
		}
		lowest = std::fmin(lowest, s.position.z);
		highest = std::fmax(highest, s.position.z);
	}
	assert(returned && s.state == CrowdState::Watching);
	assert(s.position.x == s.home.x && s.position.y == s.home.y && s.position.z == s.home.z);
	assert(highest - lowest > 100.0f);
}
int main()
{
	const float slack = 0.56f * STEP + 0.01f;
	s_crowd = {Spot(100, 0, -336, false), Spot(-200, 40, -131, true), Spot(700, 0, -336, false), Spot(0, 2000, -336, true)};
	loaded = false;
	Ground();
	for (const Spectator& s : s_crowd) assert(!s.grounded);
	loaded = true;
	Ground();
	const Spectator &road = s_crowd[0], &stand = s_crowd[1], &cliff = s_crowd[2], &raised = s_crowd[3];
	for (const Spectator& s : s_crowd) assert(s.grounded && s.readX == s.home.x && s.readY == s.home.y);
	assert(road.home.z == Height(100, 0) && road.position.z == road.home.z && road.lift == 0 && road.scale == 1.0f);
	assert(stand.home.z == -131.0f && stand.position.z == -131.0f && stand.lift == -131.0f - Height(-200, 40) && stand.scale == 1.0f);
	assert(cliff.scale == 0 && cliff.home.z == Height(700, 0));
	//a terrace built well above the landscape is a structure, not a cliff
	assert(raised.home.z == -336.0f && raised.lift == -336.0f - Height(0, 2000) && raised.lift > 260.0f && raised.scale == 1.0f);

	Spectator runner = s_crowd[0];
	RunAndReturn(runner, slack);
	Spectator terrace = s_crowd[1];
	RunAndReturn(terrace, slack);
	assert(terrace.position.z == -131.0f);

	//no reads left this frame leaves the height where it was, the next frame catches up
	Spectator held = s_crowd[0];
	CrowdScene first = Scene();
	Threaten(first, held);
	CrowdBehaviour::Think(held, first, 1.0f / 60.0f);
	for (unsigned frame = 0; frame < 10; ++frame) {
		CrowdScene empty = Scene(0);
		unsigned before = reads;
		CrowdBehaviour::Think(held, empty, 1.0f / 60.0f);
		assert(reads == before && empty.groundReads == 0);
	}
	assert(std::fabs(held.position.z - Height(held.position.x, held.position.y)) > 10.0f);
	CrowdScene one = Scene(1);
	CrowdBehaviour::Think(held, one, 1.0f / 60.0f);
	assert(one.groundReads == 0 && std::fabs(held.position.z - Height(held.position.x, held.position.y)) < 1e-3f);
	//a spectator that has not moved a ground step reads nothing
	Spectator still = s_crowd[0];
	CrowdScene idle = Scene(5);
	CrowdBehaviour::Think(still, idle, 1.0f / 60.0f);
	assert(idle.groundReads == 5 && still.position.z == still.home.z);
	//outside a loaded cell the height holds
	Spectator lost = s_crowd[0];
	CrowdScene go = Scene();
	Threaten(go, lost);
	CrowdBehaviour::Think(lost, go, 1.0f / 60.0f);
	loaded = false;
	for (unsigned frame = 0; frame < 20; ++frame) {
		CrowdScene quiet = Scene();
		CrowdBehaviour::Think(lost, quiet, 1.0f / 60.0f);
		assert(lost.position.z == lost.home.z && lost.readX == lost.home.x);
	}
	loaded = true;

	//only a ride at the spectator's own height strikes it
	const float offsets[] = {0, 40, -40, HEIGHT - 1, -(HEIGHT - 1), HEIGHT + 1, -(HEIGHT + 1), 250, -250, 600};
	for (float offset : offsets) {
		Spectator s = s_crowd[0];
		CrowdScene scene = Scene();
		scene.vehicle = 7;
		scene.vehicleSpeed = 1000.0f;
		scene.vehiclePosition = {s.position.x + 60.0f, s.position.y, s.position.z + offset};
		scene.vehicleDirection = {1.0f, 0, 0};
		unsigned before = OrganicHits::hits;
		bool struck = CrowdBehaviour::Think(s, scene, 1.0f / 60.0f);
		bool near = std::fabs(offset) < HEIGHT;
		assert(struck == near && OrganicHits::hits == before + near);
		assert((s.state == CrowdState::Down) == near);
	}
	std::puts("PASS crowd ground: roadside spots on the landscape, terraces keep their built height, fleeing and returning spectators follow sloping ground within one step under a read budget, strikes only at the ride's height");
}
'''
fixture = fixture.replace('STEP', repr(ground_step)).replace('HEIGHT', repr(strike_height))

with tempfile.TemporaryDirectory(prefix='crowd-ground-') as temporary:
    folder = Path(temporary)
    (folder / 'nvse').mkdir()
    (folder / 'nvse/GameAPI.h').write_text(api)
    main = folder / 'main.cpp'
    main.write_text(f'#include "{ROOT / "drivables/CrowdBehaviour.cpp"}"\n' + fixture)
    for flags in [('-O2',), ('-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer')]:
        exe = folder / 'ground'
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wno-unused-function', *flags, f'-I{folder}', f'-I{ROOT}',
                        f'-I{ROOT / "drivables"}', str(main), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
