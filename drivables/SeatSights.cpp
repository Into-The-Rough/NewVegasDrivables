#include "drivables/SeatSights.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "drivables/Log.h"

namespace Drivables::SeatSights {
	//sets in one second that mean something else keeps clearing the sights
	constexpr uint32_t kFightSets = 4;

	//0x8BB650 Actor::SetIronSights thiscall(actor, on, force, keep) retn 0Ch, sets process+0x228
	static void SetIronSights(Actor* actor, bool on)
	{
		ThisCall<void>(0x8BB650, actor, (UInt8)on, (UInt8)0, (UInt8)0);
	}

	static const char* EditorID(Actor* actor)
	{
		const char* id = actor->baseForm ? actor->baseForm->GetEditorID() : nullptr;
		return id && *id ? id : "actor";
	}

	void Keep(State& state, Actor* actor, bool settled, bool away, bool target, float dt)
	{
		BaseProcess* process = actor ? actor->baseProcess : nullptr;
		AnimData* animData = process ? process->GetAnimData() : nullptr;
		if (!process || !animData) return;
		state.window -= dt > 0 ? dt : 0;
		if (state.window <= 0) {
			state.window = 1.0f;
			state.sets = 0;
		}
		if (settled) {
			state.cleared = false;
			if (process->GetIsAiming() == target) return;
			SetIronSights(actor, target);
			if (state.wanted != target) {
				state.wanted = target;
				Log("seat sights: %s %08X %s, weapon slot %04X", EditorID(actor), actor->refID,
					target ? "raises its iron sights" : "lowers its iron sights", animData->animGroupIDs[AnimData::kSequence_Weapon]);
			} else if (++state.sets >= kFightSets && !state.fightLogged) {
				state.fightLogged = true;
				Log("seat sights: %s %08X has its iron sights reset %u times in a second while settled, something else sets them",
					EditorID(actor), actor->refID, state.sets);
			}
			return;
		}
		if (!away || state.cleared) return;
		state.cleared = true;
		state.wanted = false;
		if (!process->GetIsAiming()) return;
		SetIronSights(actor, false);
		Log("seat sights: %s %08X lowers its iron sights, its gun put away", EditorID(actor), actor->refID);
	}

	void Release(State& state, Actor* actor)
	{
		BaseProcess* process = actor ? actor->baseProcess : nullptr;
		if (process && !actor->GetDead() && process->GetIsAiming()) SetIronSights(actor, false);
		state = State();
	}
}
