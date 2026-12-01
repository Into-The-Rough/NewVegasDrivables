"""Compile the production animation action guard and check that nothing else reaches the engine call."""
import os
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
STUBS = r'''
#include <cassert>
#include <cstdio>
#include <initializer_list>
using UInt32 = unsigned;
struct BSAnimGroupSequence {};
struct BaseProcess { UInt32 processLevel = 0; };
struct Actor { BaseProcess* baseProcess = nullptr; UInt32 refID = 7; };
static unsigned logged;
template<class... T> void Log(const char*, T...) { ++logged; }
constexpr UInt32 kAddr_QueueAnimAction = 0x8A73E0;
static unsigned calls;
static Actor* lastActor;
static int lastAction;
static BSAnimGroupSequence* lastSequence;
template<class R> R ThisCall(UInt32 address, Actor* actor, int action, BSAnimGroupSequence* sequence)
{
	assert(address == kAddr_QueueAnimAction);
	++calls;
	lastActor = actor;
	lastAction = action;
	lastSequence = sequence;
}
'''
CHECKS = r'''
int main()
{
	BSAnimGroupSequence sequence;
	BaseProcess process;
	Actor actor;
	//no actor and no process reach nothing
	QueueAnimAction(nullptr, 14, &sequence);
	QueueAnimAction(&actor, 14, &sequence);
	assert(!calls);
	//a high process stores the action
	actor.baseProcess = &process;
	QueueAnimAction(&actor, 14, &sequence);
	assert(calls == 1 && lastActor == &actor && lastAction == 14 && lastSequence == &sequence);
	QueueAnimAction(&actor, -1, nullptr);
	assert(calls == 2 && lastAction == -1 && !lastSequence);
	//middle-high, middle-low and low processes are 0x25C bytes or less, the action fields lie past their end
	for (UInt32 level : {1u, 2u, 3u}) {
		process.processLevel = level;
		QueueAnimAction(&actor, 14, &sequence);
		assert(calls == 2);
	}
	//the first one withheld is logged, then one in 256
	assert(logged == 1);
	for (unsigned i = 0; i < 253; ++i) QueueAnimAction(&actor, 14, &sequence);
	assert(logged == 1 && calls == 2);
	QueueAnimAction(&actor, 14, &sequence);
	assert(logged == 2 && calls == 2);
	puts("anim action guard: only a high process is handed an animation action");
}
'''


def main():
	source = (ROOT / 'Drivables.cpp').read_text(encoding='utf-8', errors='replace')
	guard = re.search(r'\tvoid QueueAnimAction\(Actor\* actor, int action, BSAnimGroupSequence\* sequence\)\n\t\{.*?\n\t\}\n', source, re.S)
	assert guard, 'the guard is gone from Drivables.cpp'
	#every other use of the engine call would skip the process level test
	uses = []
	for path in [ROOT / 'Drivables.cpp', *sorted((ROOT / 'drivables').glob('*.cpp')), *sorted((ROOT / 'drivables').glob('*.h')),
			*sorted((ROOT / 'camera').glob('*.cpp')), *sorted((ROOT / 'audio').glob('*.cpp'))]:
		text = path.read_text(encoding='utf-8', errors='replace')
		for number, line in enumerate(text.splitlines(), 1):
			if 'kAddr_QueueAnimAction' in line or '0x8A73E0' in line:
				uses.append((path.relative_to(ROOT).as_posix(), number, line.strip()))
	allowed = [use for use in uses if use[2].startswith('constexpr UInt32 kAddr_QueueAnimAction') or use[2].startswith('ThisCall<void>(kAddr_QueueAnimAction, actor, action, sequence);')]
	assert len(allowed) == 2 and len(uses) == 2, uses
	with tempfile.TemporaryDirectory(prefix='drivables-anim-action-') as directory:
		temp = Path(directory)
		(temp / 'guard.cpp').write_text(STUBS + guard.group(0) + CHECKS)
		for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']):
			binary = temp / 'guard'
			subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-Werror', *flags, str(temp / 'guard.cpp'), '-o', str(binary)], check=True)
			subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
	main()
