#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/nvse/SafeWrite.h"
#include "internal/havok.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "drivables/CoreState.h"
#include "drivables/SeatBodyRelease.h"
#include "drivables/AiRideEnd.h"
#include "drivables/BicycleFall.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/MountProxyPair.h"
#include "drivables/OneBody.h"
#include "drivables/RiderAnim.h"
#include "drivables/SceneApi.h"
#include "drivables/SealedCab.h"
#include "drivables/SpawnRetirement.h"
#include "drivables/Log.h"
#include <cmath>
#include <cstdint>

namespace Drivables {
	namespace SeatBodyRelease {
		constexpr unsigned kMaxWatches = 8;
		//cc+0x54c is the controller's gravity scale, the seat zeroes it
		constexpr unsigned kGravityOffset = 0x54C;

		//the exit is kept in the vehicle's frame, it may roll on before the body is moved
		struct Watch {
			UInt32 body = 0, veh = 0;
			uintptr_t identity = 0;
			float forward = 0, right = 0, up = 0;
			float age = 0;
			bool held = false;
		};

		static Watch s_watches[kMaxWatches];

		static Actor* Body(const Watch& w)
		{
			TESForm* form = w.body ? LookupForm(w.body) : nullptr;
			if (!form || (uintptr_t)form != w.identity || !form->IsActor()) return nullptr;
			Actor* body = (Actor*)form;
			return body->IsDeleted() || !body->parentCell || !body->GetRefNiNode() ? nullptr : body;
		}

		static TESObjectREFR* Vehicle(UInt32 refID)
		{
			TESForm* form = refID ? LookupForm(refID) : nullptr;
			if (!form || !(form->IsActor() || form->typeID == kFormType_TESObjectREFR)) return nullptr;
			TESObjectREFR* veh = (TESObjectREFR*)form;
			return veh->IsDeleted() || !veh->parentCell ? nullptr : veh;
		}

		static Watch Beside(Actor* body, TESObjectREFR* veh, const AiRideEnd::Exit& exit)
		{
			float s = sinf(veh->rotation.z), c = cosf(veh->rotation.z);
			float dx = exit.at.x - veh->position.x, dy = exit.at.y - veh->position.y;
			Watch w;
			w.body = body->refID;
			w.identity = (uintptr_t)body;
			w.veh = veh->refID;
			w.forward = dx * s + dy * c;
			w.right = dx * c - dy * s;
			w.up = exit.at.z - veh->position.z;
			return w;
		}

		//MoveTo resets the ragdoll from the skeleton, the pose is baked before any move
		static void MoveBeside(Actor* body, TESObjectREFR* veh, const Watch& w)
		{
			float s = sinf(veh->rotation.z), c = cosf(veh->rotation.z);
			float x = veh->position.x + w.forward * s + w.right * c;
			float y = veh->position.y + w.forward * c - w.right * s;
			float z = AiRideEnd::StandHeight(body, veh, x, y, veh->position.z + w.up);
			MoveToRefRaw(body, veh, x - veh->position.x, y - veh->position.y, z - veh->position.z);
		}

		static void Begin(const Watch& watch)
		{
			Watch* slot = nullptr;
			for (Watch& w : s_watches)
				if (w.body == watch.body || (!slot && !w.body)) slot = &w;
			if (!slot) {
				MountProxyPair::Unbind(watch.body);
				Log("seat body: %08X not watched, every slot busy", watch.body);
				return;
			}
			*slot = watch;
		}

		//the pair stays bound until no ride drives the hull, a hold apart started earlier would end at once
		void Update(float dt)
		{
			if (!std::isfinite(dt) || dt < 0 || SaveLoadWindowOpen()) return;
			for (Watch& w : s_watches) {
				if (!w.body) continue;
				Actor* body = Body(w);
				TESObjectREFR* veh = Vehicle(w.veh);
				if (!body || !veh) {
					MountProxyPair::Unbind(w.body);
					Log("seat body: %08X watch ended, %s gone", w.body, body ? "vehicle" : "body");
					w = Watch();
					continue;
				}
				if (!w.held && !AnySessionDriving(w.veh)) {
					OneBody::HoldApart(w.veh, body);
					MountProxyPair::Unbind(w.body);
					w.held = true;
				}
				w.age += dt;
				UInt8* worldObj = nullptr;
				NiAVObject* root = nullptr;
				auto* hull = (hkpRigidBody*)HkResolveBodyByID(w.veh, &worldObj, &root);
				bool clear = hull && BicycleFall::Separated(body, hull, (bhkCharacterController*)GetCharCtrl(body));
				if (!clear && w.age < s_cfgGlobal.seatBodyClearSeconds) continue;
				if (!w.held) MountProxyPair::Unbind(w.body);
				if (!clear) MoveBeside(body, veh, w);
				Log("seat body: %08X %s %08X after %.1fs", w.body, clear ? "clear of" : "moved beside", w.veh, w.age);
				w = Watch();
			}
		}

		void Clear()
		{
			for (Watch& w : s_watches) w = Watch();
		}
	}

	void ReleaseOccupantBody(Actor* body, TESObjectREFR* veh, const NiVector3& exit)
	{
		using namespace SeatBodyRelease;
		if (!body || !veh || !body->parentCell || !body->GetRefNiNode() || SaveLoadWindowOpen()) return;
		AiRideEnd::Exit at;
		at.at = {exit.x, exit.y, exit.z};
		MoveBeside(body, veh, Beside(body, veh, at));
		Log("seat body: passenger %08X dead, moved beside %08X", body->refID, veh->refID);
	}

	void ReleaseSeatBody(Actor* body, TESObjectREFR* veh, bool alive)
	{
		using namespace SeatBodyRelease;
		UInt32 id = s_aiNpc.RefID();
		if (!id) return;
		bool dead = body && !alive;
		bool loaded = dead && veh && body->parentCell && body->GetRefNiNode() && !s_cfg.livingMount;
		bool window = SaveLoadWindowOpen();
		//a sealed or enclosed body sits inside the hull or parked above it and never falls clear
		bool inside = SealedCab::IsSealed(id) || !HasExposedRider(s_cfg);
		UInt8* worldObj = nullptr;
		NiAVObject* hullRoot = nullptr;
		auto* hull = loaded && !window && !inside
			? (hkpRigidBody*)HkResolveBodyByID(veh->refID, &worldObj, &hullRoot)
			: nullptr;
		BicycleFall::Pose pose;
		bool posed = hull && BicycleFall::Capture(body, body->GetRefNiNode(), hull, pose);
		AiRideEnd::Exit exit;
		if (loaded)
			exit = AiRideEnd::Place(body, veh, s_cfg, s_prevPos, s_heading, s_cur->aiMountRight, s_cur->aiStop.clipSeconds > 0);
		const char* reason = dead ? "driver-dead" : "driver-lost";
		SealedCab::Unseal(id, body, reason);
		s_aiNpc.ReleaseProtection(reason);
		StopSeatedRiderBody(body);
		if (IsAiBank(s_cur)) {
			UInt32 index = (UInt32)(s_cur - s_aiSessions);
			if (AiRiderActive(index)) {
				StopBicycleRider(AiRider(index), body, false);
				SetAiRiderActive(index, false);
			}
		}
		s_deckAnim = DeckAnim::Rider();
		s_cycleAnim = CycleAnim::Rider();
		if (posed) posed = BicycleFall::Restore(body, pose);
		unsigned bodies = posed ? BicycleFall::InheritMotion(body, pose) : 0;
		if (body && !HasExposedRider(s_cfg))
			if (NiNode* root = body->GetRefNiNode()) root->SetHidden(false);
		if (body)
			if (UInt8* cc = GetCharCtrl(body)) *(float*)(cc + kGravityOffset) = 1.0f;
		const char* outcome = "released";
		if (!loaded) MountProxyPair::Unbind(id);
		else if (inside && !window) {
			MountProxyPair::Unbind(id);
			MoveBeside(body, veh, Beside(body, veh, exit));
			outcome = "moved beside";
		} else {
			Begin(Beside(body, veh, exit));
			outcome = window ? "held for the save window" : "held apart";
		}
		const char* state = "gone";
		if (dead) state = "dead";
		else if (body) state = "alive";
		Log("seat body: driver %08X %s %s, pose %d bodies %u", id, state, outcome, posed ? 1 : 0, bodies);
		s_aiNpc.Reset();
	}
}
