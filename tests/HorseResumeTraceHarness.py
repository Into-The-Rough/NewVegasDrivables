#!/usr/bin/env python3
import csv
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "drivables" / "HorseResumeTrace.cpp"
FIXTURE = r'''
#include <cassert>
#include <cstring>
#include "HorseResumeTrace.h"
using UInt32 = unsigned;
struct NiFixedString {
	const char* text;
	static NiFixedString Intern(const char* name) { return {name}; }
	const char* Get() const { return text; }
};
struct NiVector3 { float x, y, z; };
struct Transform { NiVector3 translate; struct { float cr[3][3]; } rotate; };
class NiNode {
public:
	Transform m_transformLocal, m_transformWorld;
	NiNode* GetObjectByName(NiFixedString* key) {
		return !std::strcmp(key->Get(), "Bip01 L Calf") ? this : nullptr;
	}
};
class TESObjectREFR {
public:
	unsigned refID;
	NiVector3 position;
	NiNode root;
	bool IsActor() { return true; }
	NiNode* GetRefNiNode() { return &root; }
};
struct FeetState {
	unsigned footIKAvailable, footIKEnabled, footIKActive, footIKEasingOut, footIKPendingEaseOut;
	float footIKPelvisOffset;
};
class Actor : public TESObjectREFR {
public:
	FeetState* ragDollController;
};
class bhkCharacterController {
public:
	struct { unsigned supportedState; } surfaceInfo;
	float gravityMult, fallTimeElapsed;
	NiVector3 velocity;
};
struct Item { int* interpolator; float normalizedWeight, easeSpinner; unsigned priority; };
struct Blend { Item* interpArray; unsigned arraySize; };
struct Block { int* interpolator; Blend* blendInterpolator; unsigned blendIdx; };
struct Tag { NiFixedString m_kAVObjectName; };
struct Manager;
struct Sequence {
	Manager* manager;
	unsigned state, numControlledBlocks;
	Block* controlledBlocks;
	Tag* idTags;
	const char* sequenceName;
	float lastScaledTime, weight;
};
struct Manager { struct { Sequence** data; unsigned firstFreeEntry, capacity; } sequences; };
struct Idle { Sequence* agSequence; };
struct AnimData { Actor* actor; Manager* controllerMngr; Idle* idleAnim; NiNode* nSceneRoot; };
void Log(const char*, ...) {}
namespace Drivables {
	unsigned frame;
	unsigned DrivablesFrame() { return frame; }
	bhkCharacterController* GetCharCtrl(Actor*) { return nullptr; }
}
'''
MAIN = r'''
int main()
{
	using namespace HorseResumeTrace;
	Actor horse{}, rider{};
	horse.refID = 1;
	rider.refID = 2;
	horse.root.m_transformWorld.translate.z = 15;
	FeetState feet{1, 1, 0, 0, 0, 0};
	horse.ragDollController = &feet;
	Begin(&horse, rider.refID);
	feet.footIKActive = 1;
	feet.footIKPelvisOffset = -5;
	assert(Active(1) && !Active(2));
	int owner, foreign;
	Item item{&owner, .75f, .4f, 3};
	Blend blend{&item, 1};
	Block blocks[] = {{&owner, &blend, 0}, {&foreign, &blend, 0}, {&owner, &blend, 1}};
	Tag tags[] = {{Names()[CalfL]}, {Names()[CalfR]}, {Names()[ThighR]}};
	Manager manager{};
	Sequence seq{&manager, 1, 3, blocks, tags, "idle,\"A\"", 0, 1};
	Sequence* entries[] = {nullptr, &seq};
	manager.sequences = {entries, 2, 2};
	AnimData anim{&horse, &manager};
	bhkCharacterController cc{};
	cc.gravityMult = 1;
	Controller(2, &cc);
	cc.gravityMult = 0;
	Controller(2, &cc);
	for (int i = 0; i < 2; ++i) {
		horse.root.m_transformWorld.translate.z = 10 + i;
		Terrain(1, &horse.root, false);
		horse.root.m_transformWorld.translate.z = 8 + i;
		Terrain(1, &horse.root, true);
		Visual(&horse, &rider, &anim, &anim);
	}
	for (unsigned i = 0; i < 760; ++i) {
		Update(&horse, 1.0f / 75);
		++Drivables::frame;
	}
	assert(!Active(1));
	Begin(&horse, rider.refID);
	manager.sequences.firstFreeEntry = 3;
	Visual(&horse, &rider, &anim, nullptr);
	End("load reset");
	End("duplicate");
}
'''


def read(path):
    with path.open(newline="") as stream:
        rows = list(csv.reader(stream))
    keys = next(i for i, row in enumerate(rows) if row[0] == "frame")
    header = rows[keys]
    assert len(header) == len(set(header))
    return rows[:keys], [dict(zip(header, row, strict=True)) for row in rows[keys + 1:]]


def main():
    source = "\n".join(line for line in SOURCE.read_text().splitlines() if not line.startswith('#include "'))
    with tempfile.TemporaryDirectory() as temp:
        folder = Path(temp)
        (folder / "test.cpp").write_text(FIXTURE + source + MAIN)
        subprocess.run(["g++", "-std=c++17", "-DDRIVABLES_BUILD_MODE=0", "-I", SOURCE.parent,
                        "test.cpp", "-o", "test"], cwd=folder, check=True)
        subprocess.run(["./test"], cwd=folder, check=True)
        first, second = sorted(folder.glob("drivables_horse_resume_*.csv"))
        meta, rows = read(first)
        assert ["#end", "complete"] in meta and ["#clip", "1", 'idle,"A"'] in meta
        assert 751 <= len(rows) <= 752
        assert rows[0]["initial"] == "1" and float(rows[0]["before_calf_l_z"]) == 15
        assert rows[0]["horse_ik_active"] == "0"
        row = rows[1]
        assert row["horse_ik_active"] == "1" and float(row["horse_ik_offset"]) == -5
        assert row["rider_ik_controller"] == "0"
        assert row["holds"] == "2" and row["gravity_corrections"] == "1"
        assert float(row["rider_gravity"]) == 1 and row["visuals"] == "2"
        assert float(row["before_calf_l_z"]) == 10 and float(row["after_calf_l_z"]) == 9
        assert row["after_calf_r_node"] == "0" and row["rider_layers"] == "0"
        assert float(row["horse_0_calf_l_normalized"]) == .75
        assert float(row["horse_0_calf_r_normalized"]) == float(row["horse_0_thigh_r_normalized"]) == -1
        meta, rows = read(second)
        assert ["#end", "load reset"] in meta and len(rows) == 2
        assert not any(row[0] == "#clip" for row in meta)
        assert rows[1]["horse_truncated"] == "1" and rows[1]["holds"] == "0"


if __name__ == "__main__":
    main()
