#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "internal/netimmerse.h"
#include "HorseSaddleGun.h"
#include "HorseSaddleGunPolicy.h"
#include "Config.h"
#include "SceneApi.h"
#include "SessionLimits.h"
#include "Log.h"

namespace Drivables {
	extern Config s_cfgGlobal;
}

namespace HorseSaddleGun {
	using namespace HorseSaddleGunPolicy;

	struct State {
		UInt32 rider = 0;
		//compared against the live bone and its parent, never read through
		const NiNode* bone = nullptr;
		const NiAVObject* parent = nullptr;
		Carry carry;
		float pending = 0;
	};

	static State s_states[Drivables::kMaxAiSessions + 1];

	static bool Under(NiAVObject* object, NiAVObject* ancestor)
	{
		for (UInt32 depth = 0; object && depth < 48; ++depth) {
			if (object == ancestor) return true;
			object = object->m_parent;
		}
		return false;
	}

	static BipedAnim* Biped(Actor* rider)
	{
		if (!rider || (rider != PlayerCharacter::GetSingleton() && rider->typeID != kFormType_Character)) return nullptr;
		return ((Character*)rider)->bipedAnims;
	}

	//the rider's weapon bone, wherever the engine has hung it
	static NiNode* Bone(Actor* rider, NiNode* riderRoot)
	{
		BipedAnim* biped = Biped(rider);
		if (!biped || !riderRoot) return nullptr;
		BipedAnim::OptionalBone& bone = biped->bones[BipedAnim::kOptionalBone_Weapon];
		return bone.exists && bone.bone && bone.bone->m_parent && Under(bone.bone, riderRoot) ? bone.bone : nullptr;
	}

	//a rifle shown on that bone and hung from the trunk, not held in a hand
	static bool Slung(Actor* rider, NiNode* riderRoot, NiNode* bone)
	{
		BipedAnim::Data& slot = Biped(rider)->slotData[BipedAnim::kSlot_Weapon];
		if (!slot.item || slot.item->typeID != kFormType_TESObjectWEAP || !slot.object || !Under(slot.object, bone)) return false;
		UInt8 type = slot.weapon->eWeaponType;
		if (type != TESObjectWEAP::kWeapType_TwoHandRifle && type != TESObjectWEAP::kWeapType_TwoHandAutomatic
			&& type != TESObjectWEAP::kWeapType_TwoHandRifleEnergy) return false;
		static NiFixedString hands[2] = {NiFixedString::Intern("Bip01 R Hand"), NiFixedString::Intern("Bip01 L Hand")};
		for (NiFixedString& name : hands)
			if (NiAVObject* hand = riderRoot->GetObjectByName(&name))
				if (Under(bone, hand)) return false;
		return true;
	}

	static Frame Of(const NiTransform& transform)
	{
		Frame frame;
		for (unsigned r = 0; r < 3; ++r) {
			frame.translate[r] = (&transform.translate.x)[r];
			for (unsigned c = 0; c < 3; ++c) frame.rotate[r][c] = transform.rotate.cr[r][c];
		}
		frame.scale = transform.scale;
		return frame;
	}

	static void Write(NiNode* bone, const Frame& frame)
	{
		for (unsigned r = 0; r < 3; ++r) {
			(&bone->m_transformLocal.translate.x)[r] = frame.translate[r];
			for (unsigned c = 0; c < 3; ++c) bone->m_transformLocal.rotate.cr[r][c] = frame.rotate[r][c];
		}
		Drivables::UpdateSceneObject((UInt8*)bone);
	}

	void Tick(unsigned slot, float dt)
	{
		if (slot > Drivables::kMaxAiSessions || !std::isfinite(dt) || dt <= 0) return;
		float& pending = s_states[slot].pending;
		pending = pending + dt > kLongestStep ? kLongestStep : pending + dt;
	}

	void Apply(unsigned slot, NiAVObject* saddle, Actor* rider, NiNode* riderRoot, bool stowed)
	{
		if (slot > Drivables::kMaxAiSessions) return;
		State& state = s_states[slot];
		float dt = state.pending;
		state.pending = 0;
		NiNode* bone = Bone(rider, riderRoot);
		if (!bone) {
			state = State();
			return;
		}
		if (state.rider != rider->refID || state.bone != bone || state.parent != bone->m_parent) {
			state.carry = Carry();
			state.rider = rider->refID;
			state.bone = bone;
			state.parent = bone->m_parent;
		}
		TempNiRefObject lease(bone);
		Frame now = Of(bone->m_transformLocal), seat;
		bool placed = false;
		if (saddle && Drivables::s_cfgGlobal.horseSaddleGuns && Slung(rider, riderRoot, bone)) {
			Frame saddleWorld = Of(saddle->m_transformWorld), parentWorld = Of(bone->m_parent->m_transformWorld);
			if (Finite(saddleWorld) && Finite(parentWorld)) {
				seat = Seat(saddleWorld, parentWorld);
				placed = true;
			}
		}
		bool carried = state.carry.weight > 0;
		Frame out;
		if (Step(state.carry, now, placed ? &seat : nullptr, stowed, dt, out)) Write(bone, out);
		if (carried != state.carry.weight > 0)
			Log("saddle gun: rider %08X's gun %s", rider->refID, carried ? "goes back to the rider" : "goes to the saddle");
	}

	void Clear(unsigned slot)
	{
		if (slot > Drivables::kMaxAiSessions) return;
		State& state = s_states[slot];
		if (state.carry.wrote) {
			TESForm* form = Drivables::LookupForm(state.rider);
			Actor* rider = form && form->GetIsReference() && form->IsActor() ? (Actor*)form : nullptr;
			NiNode* root = rider ? rider->GetRefNiNode() : nullptr;
			NiNode* bone = Bone(rider, root);
			if (bone && bone == state.bone && bone->m_parent == state.parent && Held(Of(bone->m_transformLocal), state.carry.written))
				Write(bone, state.carry.base);
		}
		state = State();
	}
}
