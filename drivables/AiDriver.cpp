#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "AiDriver.h"
#include "ActorProtectionApi.h"
#include "SceneApi.h"
#include "Log.h"

namespace Drivables::AiDriver
{
	bool State::Matches(UInt32 id, const Actor* actor) const
	{
		return refID == id && identity == (UInt32)actor;
	}

	Actor* State::OwnedActor() const
	{
		if (!refID) return nullptr;
		TESForm* form = LookupForm(refID);
		if (!form || (UInt32)form != identity || !form->IsActor()) return nullptr;
		Actor* actor = (Actor*)form;
		return !actor->IsDeleted() && actor->baseForm && actor->baseForm->refID == baseID
			? actor : nullptr;
	}

	Actor* State::Resolve() const
	{
		Actor* actor = OwnedActor();
		if (!actor) return nullptr;
		return actor->parentCell && !actor->GetDisabled() && !actor->GetDead() ? actor : nullptr;
	}

	void State::Bind(Actor* actor)
	{
		refID = actor->refID;
		identity = (UInt32)actor;
		baseID = actor->baseForm ? actor->baseForm->refID : 0;
		ghostOwned = !ActorHasGhost(actor) && !actor->GetIsGhost();
	}

	void State::ApplyProtection(Actor* actor, bool protect)
	{
		if (ghostOwned && ghosted != protect) {
			SetActorGhost(actor, protect);
			ghosted = protect;
		}
		released = false;
	}

	void State::Restrain(Actor* actor)
	{
		//actor's sit cache at +0x1ac; do not substitute package/animation dispatch
		actor->sitSleepState = 3;
		restrained = true;
	}

	void State::ReleaseProtection(const char* reason)
	{
		if (!ghosted && !restrained) return;
		//unloaded or dead riders still own saved extras; only seating needs a live cell
		Actor* actor = OwnedActor();
		if (actor) {
			if (ghosted && ghostOwned) SetActorGhost(actor, false);
			if (restrained && actor->sitSleepState == 3) actor->sitSleepState = 0;
		}
		Log("ai: driver protection released ref %08X reason %s resolved %u owned %u",
			refID, reason, actor != nullptr, ghostOwned);
		ghosted = false;
		restrained = false;
	}

	void State::BeforeSave(bool aiDriving)
	{
		if (!aiDriving || !refID || released) return;
		ReleaseProtection("save");
		released = true;
		Log("ai: driver sit and ghost state released for save");
	}

	void State::Reset()
	{
		*this = State();
	}
}
