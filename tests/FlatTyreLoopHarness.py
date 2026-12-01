"""Drive the production flat-tyre flap loop: only the player's own ride plays it, and its pitch is an offset from the sample's rate."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

stubs = {
    'nvse/GameSound.h': 'struct Sound {unsigned soundKey=0xFFFFFFFF;};\n',
    'drivables/Config.h': 'namespace Drivables { struct Config { float flatPullG=0.13f, flatDrag=1.6f, flatLoopDb=-12.0f;'
                          ' float wheelRadF=30.5f, wheelRadR=34.5f; char sndFlatLoop[96]="flat_lp.wav"; }; }\n',
    'audio/LoopApi.h': r'''
#include <strings.h>
struct Sound;
namespace Drivables
{
	using SoundHandle = Sound;
	inline bool SoundDisabled(const char* path) { return !path[0] || !strcasecmp(path, "none"); }
	void StartLoopFile(SoundHandle* handle, const char* file, float volume);
	void StopLoopHandle(SoundHandle& handle);
	void SetLoopVolDb(SoundHandle& handle, float db);
	void SetLoopPitchPct(SoundHandle& handle, float pct);
}
''',
}

test = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include "nvse/GameSound.h"
#include "drivables/Config.h"
#include "audio/LoopApi.h"
#include "drivables/FlatTyreFeel.h"
namespace Drivables {
int starts = 0, stops = 0;
float pitch = -1000;
unsigned next = 1;
void StartLoopFile(SoundHandle* handle, const char*, float) { ++starts; handle->soundKey = next++; }
void StopLoopHandle(SoundHandle& handle) { ++stops; handle.soundKey = 0xFFFFFFFF; }
void SetLoopVolDb(SoundHandle&, float) {}
void SetLoopPitchPct(SoundHandle&, float pct) { pitch = pct; }
}
using namespace Drivables;
int main()
{
	Config c;
	float flat[6] = {1, 0, 0, 0, 0, 0};
	float revolutionsTwo = 2.0f * 6.2831853f * (c.wheelRadF / 70.0f);
	FlatTyreFeel::Frame coast{flat, revolutionsTwo, 1, false, false, false};
	FlatTyreFeel::Update(c, coast);
	assert(starts == 0 && stops == 0);
	FlatTyreFeel::Frame player{flat, revolutionsTwo, 1, false, false, true};
	FlatTyreFeel::Update(c, player);
	assert(starts == 1 && std::fabs(pitch) < 0.01f);
	FlatTyreFeel::Release();
	assert(stops == 1);
	//a coasting car left behind never restarts it once the player has let go
	for (int i = 0; i < 10; ++i) FlatTyreFeel::Update(c, coast);
	assert(starts == 1 && stops == 1);
	FlatTyreFeel::Update(c, player);
	assert(starts == 2);
	//and never stops the player's own loop either
	FlatTyreFeel::Update(c, coast);
	assert(stops == 1);
	FlatTyreFeel::Frame fast{flat, 20.0f, 1, false, false, true};
	FlatTyreFeel::Update(c, fast);
	assert(pitch <= 200.0f && pitch >= -60.0f);
	FlatTyreFeel::Frame crawl{flat, 0.6f, 1, false, false, true};
	FlatTyreFeel::Update(c, crawl);
	assert(std::fabs(pitch + 60.0f) < 0.01f);
	FlatTyreFeel::Frame parked{flat, 0.2f, 1, false, false, true};
	FlatTyreFeel::Update(c, parked);
	assert(stops == 2);
	std::puts("PASS flat-tyre loop: player's ride only, offset pitch, release holds against coasting cars");
}
'''

with tempfile.TemporaryDirectory(prefix='flat-tyre-loop-') as directory:
    path = Path(directory)
    for name, text in stubs.items():
        (path / name).parent.mkdir(parents=True, exist_ok=True)
        (path / name).write_text('#pragma once\n' + text)
    (path / 'test.cpp').write_text(test)
    sources = [str(path / 'test.cpp'), str(ROOT / 'drivables/FlatTyreFeel.cpp')]
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-I', str(path), '-I', str(ROOT),
                    *sources, '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True)
