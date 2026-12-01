#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "RiderOnFootTrace.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables::RiderOnFootTrace {
	void Update(State& state, Actor* actor, unsigned vehicle, bool riding, bool fighting, float dt)
	{
#if DRIVABLES_BUILD_MODE == 0
		if (!actor || !std::isfinite(dt) || dt <= 0) return;
		if (riding) {
			state.ridden = true;
			state.remaining = 0;
			return;
		}
		if (state.ridden) {
			state.ridden = false;
			state.remaining = 60;
			state.poll = 0;
		}
		if (state.remaining <= 0) return;
		state.remaining -= dt;
		state.poll -= dt;
		if (state.poll > 0) return;
		state.poll = .5f;
		BaseProcess* process = actor->baseProcess;
		AnimData* data = process ? process->GetAnimData() : nullptr;
		TESPackage* package = process ? process->GetCurrentPackage() : nullptr;
		bool sneak = actor->IsSneaking();
		Log("rider onfoot: %08X bike %08X elapsed %.1f combat %u sneak %u life %u sit %u package %08X type %u anim %p pos %.1f/%.1f/%.1f",
			actor->refID, vehicle, 60 - state.remaining, fighting, sneak, actor->lifeState, actor->sitSleepState,
			package ? package->refID : 0, package ? unsigned(package->type) : 255, data,
			actor->position.x, actor->position.y, actor->position.z);
		if (!data || data->actor != actor) return;
		Log("rider onfoot pose: %08X root-z %.1f pelvis-z %.1f pelvis-local %.1f idle %08X queued %08X",
			actor->refID, data->nSceneRoot ? data->nSceneRoot->m_transformWorld.translate.z : 0,
			data->nPelvis ? data->nPelvis->m_transformWorld.translate.z : 0,
			data->nPelvis ? data->nPelvis->m_transformLocal.translate.z : 0,
			data->idleAnim && data->idleAnim->idleForm ? data->idleAnim->idleForm->refID : 0,
			data->queuedIdleAnim && data->queuedIdleAnim->idleForm ? data->queuedIdleAnim->idleForm->refID : 0);
		for (unsigned slot = 0; slot < sizeof(data->animSequence) / sizeof(*data->animSequence); ++slot) {
			const auto* sequence = data->animSequence[slot];
			if (sequence)
				Log("rider onfoot anim: %08X slot %u group %04X state %u weight %.2f time %.3f %s",
					actor->refID, slot, data->animGroupIDs[slot], unsigned(sequence->state), sequence->weight,
					sequence->lastScaledTime, sequence->sequenceName ? sequence->sequenceName : "none");
		}
#endif
	}
}
