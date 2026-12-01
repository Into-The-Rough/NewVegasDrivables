"""Exercise retirement against the disabled-actor script-list contract and callbacks."""
import ast
import os
import re
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
tree = ast.parse((ROOT / 'tests/SpawnRetirementHarness.py').read_text())
prefix = next(ast.literal_eval(node.value) for node in tree.body
              if isinstance(node, ast.Assign) and any(isinstance(t, ast.Name) and t.id == 'prefix' for t in node.targets))
prefix = prefix.split('OWNER')[0]
prefix = prefix.replace('bool disabled=false,deleted=false;', 'bool disabled=false,deleted=false,baseScript=false,inventoryScript=false;')
prefix = prefix.replace('ref->flags&=~0x400u;', 'ref->flags&=~0x400u;Dispatch("persist",ref->refID);')
prefix = prefix.replace('ref->disabled=true;if(!retainProcess)', '''
if(ref->baseProcess && (ref->baseScript || ref->inventoryScript) && ref->parentCell && ref->parentCell->renderData)
 ref->parentCell->renderData->scriptedNonActors.entries.push_back(ref);
ref->disabled=true;if(!retainProcess)''')
prefix = prefix.replace('ref->deleted=true;Event("delete",ref->refID);', '''
assert(!cellLocks);
//native destruction clears inventory before conditionally unlisting scripted refs
ref->inventoryScript=false;
if(ref->parentCell && ref->parentCell->renderData){
 auto& entries=ref->parentCell->renderData->scriptedNonActors.entries;
 if(ref->baseScript){auto found=std::find(entries.begin(),entries.end(),ref);if(found!=entries.end())entries.erase(found);}
 assert(std::find(entries.begin(),entries.end(),ref)==entries.end());
}
ref->deleted=true;Event("delete",ref->refID);''')
prefix = prefix.replace('void Log(const char* fmt,...){', 'void Log(const char* fmt,...){assert(!cellLocks);')
owner = '\n'.join(line for line in (ROOT / 'drivables/SpawnRetirement.cpp').read_text().splitlines()
                  if not line.startswith('#include'))
tests = r'''
using namespace Drivables;
static Actor actors[3];
static TESForm base, otherBase;
static Process process;
static TESObjectCELL cells[2];
static TESObjectCELL::RenderData data[2];

static void Fresh()
{
	assert(!cellLocks);
	callback = {};
	s_doomedActors.clear();
	s_spawnedActorWorld = 1;
	s_updatingDoomedActors = false;
	forms.clear();
	events.clear();
	game.flags = 0;
	gamePtr = &game;
	retainProcess = refuseDisable = false;
	base = {}; base.refID = 10;
	otherBase = {}; otherBase.refID = 11;
	for (unsigned i = 0; i < 2; ++i) {
		data[i] = {}; cells[i] = {};
		cells[i].refID = 100 + i;
		cells[i].renderData = &data[i];
	}
	for (unsigned i = 0; i < 3; ++i) {
		actors[i] = {};
		actors[i].refID = 0xFF000100 + i;
		actors[i].actor = true;
		actors[i].baseForm = &base;
		actors[i].parentCell = &cells[0];
		actors[i].baseProcess = &process;
		forms[actors[i].refID] = &actors[i];
	}
}

static void Tick() { SpawnRetirement::Update(CombatSurrogatePolicy::kRetryDelay); }

int main()
{
	for (unsigned script = 0; script < 4; ++script) {
		Fresh();
		Actor& actor = actors[0];
		actor.inventoryScript = (script & 1) != 0;
		actor.baseScript = (script & 2) != 0;
		assert(SafeDeleteSpawnedRef(&actor));
		assert(!actor.deleted && !actor.baseProcess);
		assert(data[0].scriptedNonActors.entries.size() == unsigned(script != 0));
		Tick();
		assert(actor.deleted && data[0].scriptedNonActors.entries.empty());
		assert(cells[0].removals == unsigned(script != 0) && !cellLocks);
	}
	for (unsigned copies : {1u, 2u, 17u, 80u}) {
		Fresh();
		auto& entries = data[0].scriptedNonActors.entries;
		entries = {&actors[1], nullptr, &actors[2]};
		entries.insert(entries.begin() + 1, copies, &actors[0]);
		SafeDeleteSpawnedRef(&actors[0]);
		unsigned frames = 0;
		while (!actors[0].deleted) {
			unsigned before = cells[0].removals;
			Tick();
			assert(cells[0].removals - before <= REMOVAL_BUDGET && ++frames <= copies);
		}
		assert(entries == (std::vector<TESObjectREFR*>{&actors[1], nullptr, &actors[2]}));
		unsigned removals = cells[0].removals;
		Tick(); assert(cells[0].removals == removals);
	}
	Fresh();
	data[0].scriptedNonActors.entries = {nullptr, &actors[0]};
	SafeDeleteSpawnedRef(&actors[0]); Tick();
	assert(actors[0].deleted);
	Fresh();
	actors[0].flags |= 0x4000;
	actors[0].inventoryScript = true;
	SafeDeleteSpawnedRef(&actors[0]); Tick();
	assert(actors[0].deleted && !(actors[0].flags & 0x4000));
	assert(!LookupForm(actors[0].refID) && data[0].scriptedNonActors.entries.empty());
	Fresh();
	data[0].scriptedNonActors.entries = {&actors[0]};
	cells[0].refuseRemoval = true;
	SafeDeleteSpawnedRef(&actors[0]); Tick();
	assert(!actors[0].deleted && !s_doomedActors.empty() && cells[0].removals == 1);
	cells[0].refuseRemoval = false; Tick(); assert(actors[0].deleted);
	for (bool absentCell : {false, true}) {
		Fresh();
		if (absentCell) actors[0].parentCell = nullptr;
		else cells[0].renderData = nullptr;
		SafeDeleteSpawnedRef(&actors[0]); Tick(); assert(actors[0].deleted && !cellLocks);
	}
	Fresh();
	for (unsigned i = 0; i < 2; ++i) {
		actors[i].inventoryScript = true;
		SafeDeleteSpawnedRef(&actors[i]);
	}
	Tick(); assert(actors[0].deleted && actors[1].deleted && data[0].scriptedNonActors.entries.empty());

	for (unsigned edge = 0; edge < 2; ++edge) {
		for (unsigned action = 0; action < 9; ++action) {
			Fresh();
			Actor& actor = actors[0];
			actor.inventoryScript = true;
			game.flags = 2; SafeDeleteSpawnedRef(&actor); game.flags = 0;
			if (edge) actor.flags |= 0x400;
			bool fired = false;
			callback = [&](const char* at, UInt32 id) {
				if (fired || std::strcmp(at, edge ? "persist" : "disable")) return;
				assert(!cellLocks); fired = true;
				if (action == 0) SpawnRetirement::Reset(false);
				if (action == 1) forms.erase(id);
				if (action == 2) { actors[1].refID = id; forms[id] = &actors[1]; }
				if (action == 3) actor.baseForm = &otherBase;
				if (action == 4) game.flags = 2;
				if (action == 5) {
					data[1].scriptedNonActors.entries = data[0].scriptedNonActors.entries;
					data[0].scriptedNonActors.entries.clear();
					actor.parentCell = &cells[1];
				}
				if (action == 6) { SafeDeleteSpawnedRef(&actor); Tick(); }
				if (action == 7) actor.baseProcess = &process;
				if (action == 8) actor.disabled = false;
			};
			Tick(); callback = {};
			assert(fired && !cellLocks && !s_updatingDoomedActors);
			if (action < 5 || action > 6) assert(!actor.deleted && !cells[0].removals && !cells[1].removals);
			else assert(actor.deleted && data[0].scriptedNonActors.entries.empty() && data[1].scriptedNonActors.entries.empty());
			if (action == 4) { game.flags = 0; Tick(); assert(actor.deleted); }
		}
	}
	Fresh();
	actors[0].isInCombat = true;
	callback = [](const char* at, UInt32) { if (!std::strcmp(at, "combat")) game.flags = 2; };
	SafeDeleteSpawnedRef(&actors[0]);
	assert(!actors[0].disabled && !actors[0].deleted);
	callback = {}; game.flags = 0; Tick(); assert(actors[0].deleted);
	Fresh();
	game.flags = 2;
	SafeDeleteSpawnedRef(&actors[0]); SafeDeleteSpawnedRef(&actors[1]);
	game.flags = 0;
	callback = [](const char* at, UInt32) { if (!std::strcmp(at, "disable")) game.flags = 2; };
	Tick();
	assert(!actors[0].deleted && !actors[1].deleted && !actors[1].disabled);
	callback = {}; game.flags = 0; Tick();
	assert(actors[0].deleted && actors[1].deleted);
	puts("script retirement: inventory teardown, duplicates, bounded retry, cells, identity and save/load callbacks passed");
}
'''
tests = tests.replace('REMOVAL_BUDGET', re.search(r'constexpr\s+UInt32\s+kRemovalBudget\s*=\s*(\d+)', owner).group(1))

with TemporaryDirectory(prefix='retirement-script-list-') as temporary:
    work = Path(temporary)
    cpp = work / 'test.cpp'
    cpp.write_text(prefix + owner + tests)
    for name, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined',
                                                             '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = work / name
        subprocess.run(['g++', '-std=c++17', '-Wno-multichar', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True, env=dict(os.environ, ASAN_OPTIONS='detect_leaks=1'))
