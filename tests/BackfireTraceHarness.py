"""Check the bounded observer against asynchronous Sound::IsPlaying semantics."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'audio/StartupTrace.cpp').read_text()
observer = source[source.index('namespace StartupTrace'):source.index('\n\tbool Active()')]
fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <map>
static unsigned clockMs = 1000, queries = 0, logs = 0;
static std::map<unsigned, bool> playing;
unsigned GetTickCount() { return clockMs; }
void Log(const char*, ...) { ++logs; }
struct BSWin32Audio { static void* Get() { return (void*)1; } };
struct Sound {
    unsigned soundKey = ~0u;
    unsigned char byte04 = 0;
    unsigned unk08 = 0;
    bool IsPlaying() { assert(byte04 == 0 && unk08 == 0); ++queries; return playing[soundKey]; }
};
'''
checks = r'''
}
using namespace StartupTrace;
unsigned Live() { unsigned n = 0; for (const auto& v : s_backfires) n += v.key != ~0u; return n; }
void Poll(unsigned menu = 1) { clockMs += 20; PollBackfires(menu, false); }
int main() {
    Backfire(1, 42, false, true, .7f, false);
    Poll(); Poll();
    assert(Live() == 1 && !s_backfires[0].seen);
    playing[1] = true; Poll();
    assert(s_backfires[0].seen);
    unsigned count = logs; Poll(); assert(logs == count);
    playing[1] = false; Poll(); assert(Live() == 0);
    Backfire(2, 42, true, true, .95f, false);
    clockMs += kBackfireTimeoutMs; Poll(); assert(Live() == 0);
    Backfire(3, 42, true, true, .95f, false);
    playing[3] = true; Poll();
    playing[3] = false; Poll(2); assert(Live() == 1);
    playing[3] = true; Poll(); assert(Live() == 1);
    ClearBackfires(); assert(Live() == 0);
    Backfire(4, 42, false, false, .6f, false); assert(Live() == 0);
    for (unsigned i = 10; i < 30; ++i) Backfire(i, 42, false, true, .6f, false);
    assert(Live() == kBackfireCapacity);
    unsigned before = queries; Poll(); assert(queries - before == kBackfireCapacity);
    ClearBackfires(); clockMs = ~0u - 10;
    Backfire(40, 42, false, true, .6f, false);
    Poll(); assert(Live() == 1);
    playing[40] = true; Poll(); playing[40] = false; Poll(); assert(Live() == 0);
    std::puts("PASS backfire observer: pending/start/end, timeout, pause, rejection, capacity, reset and tick wrap");
}
'''
with tempfile.TemporaryDirectory(prefix='backfire-trace-') as tmp:
    cpp = Path(tmp) / 'test.cpp'
    exe = Path(tmp) / 'test'
    cpp.write_text(fixture + observer + checks)
    subprocess.run(['g++', '-std=c++17', '-O2', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
