"""Compile the production crash site module against engine-boundary stubs."""
import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
STUBS = r'''
#pragma once
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
using UInt32 = unsigned;
struct NiVector3 { float x=0,y=0,z=0; NiVector3()=default; NiVector3(float a,float b,float c):x(a),y(b),z(c){} };
struct TESObjectREFR {
    UInt32 refID=1; NiVector3 position; bool disabled=false, loaded=true;
    bool GetDisabled() const { return disabled; }
    void* GetRefNiNode() { return loaded ? this : nullptr; }
};
struct PlayerCharacter { void* parentCell=this; static PlayerCharacter* GetSingleton(); };
struct InterfaceManager { unsigned currentMode=1; static InterfaceManager* GetSingleton(); };
namespace Drivables {
void Log(const char*, ...);
namespace OneBody {
bool RecoverParkedAircraft(TESObjectREFR* hull, const NiVector3& site, bool commit);
bool LandHeight(TESObjectREFR* hull, float x, float y, float* outZ);
bool LevelGroundNear(TESObjectREFR* hull, const NiVector3& centre, unsigned& cursor, NiVector3& site);
}
}
'''
CHECKS = r'''
using namespace Drivables;
using namespace WorldDistributionPolicy;
static PlayerCharacter player;
static InterfaceManager ui;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
InterfaceManager* InterfaceManager::GetSingleton() { return &ui; }
void Drivables::Log(const char*, ...) {}
static float land = kCrashLand;
static bool landKnown = true;
static unsigned level = 100, blocked = 0;
static std::vector<NiVector3> centres, stood, checked;
static std::vector<unsigned> cursors;
bool OneBody::LandHeight(TESObjectREFR*, float x, float y, float* z)
{
	assert(x == kCrashPose[0] && y == kCrashPose[1]);
	*z = land;
	return landKnown;
}
//site n of a centre lies n units east of it, the first `level` sites of a centre have no level land
bool OneBody::LevelGroundNear(TESObjectREFR*, const NiVector3& centre, unsigned& cursor, NiVector3& site)
{
	centres.push_back(centre);
	cursors.push_back(cursor);
	if (cursor < level) cursor = level;
	if (cursor >= 41) return false;
	site = NiVector3(centre.x + cursor, centre.y, 9000);
	++cursor;
	return true;
}
bool OneBody::RecoverParkedAircraft(TESObjectREFR* hull, const NiVector3& site, bool commit)
{
	(commit ? stood : checked).push_back(site);
	if (blocked) { --blocked; return false; }
	if (commit) hull->position = site;
	return true;
}
static TESObjectREFR aircraft, wreck;
static void reset()
{
	CrashSite::Reset();
	aircraft = TESObjectREFR();
	aircraft.position = NiVector3(kCrashPose[0], kCrashPose[1], kCrashPose[2]);
	wreck = TESObjectREFR();
	wreck.position = NiVector3(kCrashWreckPose[0], kCrashWreckPose[1], kCrashWreckPose[2]);
	land = kCrashLand;
	landKnown = true;
	level = 0;
	blocked = 0;
	ui.currentMode = 1;
	centres.clear(); stood.clear(); checked.clear(); cursors.clear();
}
static void tick(unsigned seconds = 1)
{
	for (unsigned i = 0; i < seconds * 2; ++i) CrashSite::Update(&aircraft, &wreck, .5f);
}
int main()
{
	static_assert(AtCrashWreck(kCrashWreckPose[0], kCrashWreckPose[1], kCrashWreckPose[2]));
	static_assert(AtCrashWreck(kCrashWreckPose[0] + kCrashSiteDrift, kCrashWreckPose[1], kCrashWreckPose[2]));
	static_assert(!AtCrashWreck(kCrashWreckPose[0] + kCrashSiteDrift + 1, kCrashWreckPose[1], kCrashWreckPose[2]));
	//the wreck as Mojave Scenery Overhaul stands it, and the land it lays over the crash pose
	static_assert(!AtCrashWreck(5143.51f, -121208.01f, 7831.54f) && !OnCrashLand(kCrashLand + 692.5f));
	static_assert(OnCrashLand(kCrashLand) && OnCrashLand(kCrashLand + kCrashSiteDrift) && OnCrashLand(kCrashLand - kCrashSiteDrift));
	static_assert(!OnCrashLand(kCrashLand + kCrashSiteDrift + 1) && !OnCrashLand(kCrashLand - kCrashSiteDrift - 1));

	//the site as shipped leaves the aircraft in its crash pose
	reset(); tick(5);
	assert(centres.empty() && stood.empty());
	//an unknown wreck and unread land do not count against it
	reset(); landKnown = false; land = 9000;
	for (unsigned i = 0; i < 10; ++i) CrashSite::Update(&aircraft, nullptr, .5f);
	assert(centres.empty() && stood.empty());

	//reshaped land stands the aircraft on level ground ringed out from the crash pose
	reset(); land = kCrashLand + 692.5f; tick();
	assert(centres.size() == 1 && centres[0].x == kCrashPose[0] && centres[0].y == kCrashPose[1] && cursors[0] == 0);
	assert(stood.size() == 1 && stood[0].x == kCrashPose[0] && aircraft.position.z == 9000);
	//once stood it is out of the crash pose and left alone
	tick(5);
	assert(centres.size() == 1 && stood.size() == 1);

	//a wreck another plugin moved is the centre
	reset(); wreck.position = NiVector3(5143.51f, -121208.01f, 7831.54f); tick();
	assert(centres.size() == 1 && centres[0].x == wreck.position.x && centres[0].y == wreck.position.y);
	assert(stood.size() == 1 && stood[0].x == wreck.position.x);

	//one site a second, a refused site hands on to the next of the ring
	reset(); land = 0; blocked = 2; level = 3;
	CrashSite::Update(&aircraft, &wreck, .5f);
	assert(centres.size() == 1 && stood.size() == 1);
	CrashSite::Update(&aircraft, &wreck, .5f);
	assert(centres.size() == 1);
	tick(); tick();
	assert(cursors[1] == 4 && cursors[2] == 5 && stood.size() == 3 && stood[2].x == kCrashPose[0] + 5);
	assert(aircraft.position.x == kCrashPose[0] + 5);

	//a ring with no level land hands on to the pad, then the search rests
	reset(); land = 0; level = 41; tick();
	assert(centres.size() == 1 && stood.empty());
	tick();
	assert(centres.size() == 2 && centres[1].x == kCrashPad[0] && centres[1].y == kCrashPad[1] && cursors[1] == 0);
	tick(29);
	assert(centres.size() == 2);
	level = 0; tick(2);
	assert(centres.size() == 3 && centres[2].x == kCrashPose[0] && stood.size() == 1);

	//nothing is tried in a menu, without a scene, while hidden or away from the crash pose
	reset(); land = 0; ui.currentMode = 2; tick(3); assert(centres.empty());
	reset(); land = 0; aircraft.loaded = false; tick(3); assert(centres.empty());
	reset(); land = 0; aircraft.disabled = true; tick(3); assert(centres.empty());
	reset(); land = 0; aircraft.position.x += 651; tick(3); assert(centres.empty());

	//the repaired aircraft takes the pad when it can
	bool onPad = false;
	reset(); assert(CrashSite::Recover(&aircraft, false, &onPad) && onPad && checked.size() == 1 && centres.empty());
	assert(checked[0].x == kCrashPad[0] && checked[0].y == kCrashPad[1] && checked[0].z == kCrashPad[2]);
	assert(CrashSite::Recover(&aircraft, true, &onPad) && onPad && stood.size() == 1 && aircraft.position.x == kCrashPad[0]);
	//a blocked pad rings out for level ground, the check and the commit settle on the same site
	reset(); blocked = 1; assert(CrashSite::Recover(&aircraft, false, &onPad) && !onPad);
	assert(centres.size() == 1 && centres[0].x == kCrashPad[0] && cursors[0] == 1 && checked.size() == 2);
	blocked = 1; assert(CrashSite::Recover(&aircraft, true, &onPad) && !onPad);
	assert(stood.size() == 2 && stood[1].x == checked[1].x && aircraft.position.x == kCrashPad[0] + 1);
	//two ringed sites are tried, no more
	reset(); blocked = 9; assert(!CrashSite::Recover(&aircraft, true, &onPad) && !onPad && stood.size() == 3);
	reset(); blocked = 1; level = 41; assert(!CrashSite::Recover(&aircraft, true) && stood.size() == 1);
	puts("crash site: altered site, search order, pacing and repaired recovery passed");
}
'''


def main():
	source = (ROOT / 'drivables/CrashSite.cpp').read_text()
	with tempfile.TemporaryDirectory(prefix='drivables-crash-site-') as directory:
		temp = Path(directory)
		(temp / 'crash_site_stubs.h').write_text(STUBS)
		(temp / 'nvse').mkdir()
		for name in ('nvse/GameAPI.h', 'nvse/GameObjects.h', 'nvse/GameUI.h', 'OneBody.h', 'Log.h'):
			(temp / name).write_text('#include "crash_site_stubs.h"\n')
		(temp / 'crash_site.cpp').write_text(source + CHECKS)
		for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']):
			binary = temp / 'crash_site'
			subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', *flags, '-I', str(temp), '-I', str(ROOT / 'drivables'),
				str(temp / 'crash_site.cpp'), '-o', str(binary)], check=True)
			subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
	main()
