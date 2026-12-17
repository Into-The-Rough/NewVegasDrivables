#include "nvse/GameAPI.h"
#include "VehicleProfiles.h"
#include "KitFits.h"
#include "HullPersistence.h"
#include "SpawnRetirement.h"
#include "VehicleReference.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "nvse/GameExtraData.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/RecoveryPlacement.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SuspensionContactShadow.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/RecoveryHeuristic.h"
#include "drivables/VehicleBailout.h"
#include "drivables/VehicleRadio.h"
#include "drivables/APCRearRamp.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <map>
#include <new>
#include <set>
#include <algorithm>
#include <intrin.h>
#include <float.h>
#include <cstddef>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include "drivables/CoreState.h"
#include "drivables/BicycleFall.h"
#include "drivables/HavokPhysics.h"
#include "drivables/ParkedVehicles.h"
#include "drivables/OneBody.h"
#include "drivables/CarCrush.h"
#include "drivables/BumperContacts.h"
#include "drivables/RestingVehicle.h"
#include "dynamics/ParkedTyre.h"
#include "dynamics/MotorcycleStance.h"
#include "drivables/OneBodyPolicy.h"
#include "drivables/MotorcycleParking.h"
#include "drivables/PuncturedTyre.h"
#include "dynamics/VertibirdGear.h"
#include "drivables/Plane.h"
#include "drivables/PlaneGearCollision.h"
#include "drivables/Rotorcraft.h"
#include "drivables/FlightQuery.h"
#include "drivables/RideApi.h"
#include "drivables/WorldClock.h"

namespace Drivables
{
	namespace OneBody
	{
		enum GearClip { kGearDeploy, kGearRetract, kGearDown, kGearUp, kGearClipCount };
		struct GearState
		{
			VertibirdGear::State policy;
			UInt32 rootToken = 0;
			UInt32 managerToken = 0;
			float retry = 0;
			float scale = 1;
			float progress = -1;
			float stalled = 0;
			bool available = false;
			bool moving = false;
			bool down = false;
			bool warned = false;
			bool datumQueued = false;
			int observed = -1;
		};
		struct HullState
		{
			UInt32 profileForm = 0;
			float hp = -1.0f;
			bool groundOnConfigure = false;
			bool settlePending = false;
			//a hull adopted where it was placed and given no resting tyre support, a two wheeler among them takes its stance
			bool stanceOnConfigure = false;
			bool destroyPending = false;
			bool crushed = false;
			bool datumPending = false;
			OneBodyPolicy::ParkedDatumResult datumResult = OneBodyPolicy::kParkedDatumUnloaded;
			UInt32 datumFailures = 0;
			float datumRetryWait = 0;
			UInt8* configuredBody = nullptr;
			GearState gear;
		};
		static std::map<UInt32, HullState> s_hulls;	//persistent registry, 'DRVH'
		static std::set<UInt32> s_pendingCfg;	//hulls awaiting a live body
		static std::set<UInt32> s_condemned;	//legacy creatures to delete
		static std::map<UInt32, UInt32> s_migratedHull;	//legacy creature -> its hull
		static std::map<UInt32, float> s_doomed;	//disabled actors awaiting safe deletion
		struct BumpedSettle {
			float rest = 0, age = 0, report = 0;
			RestingVehicle::BumpedSupport support;
		};
		static std::map<UInt32, BumpedSettle> s_bumped;	//dynamic settle owner
		static unsigned s_bumpGeneration;
		static bool s_promoting;
		struct DatumSyncAudit
		{
			float targetZ = 0;
			UInt32 nextFrame = 0;
			UInt8 sample = 1;
		};
		static std::map<UInt32, DatumSyncAudit> s_datumSyncAudits;
		static UInt32 s_pendingActivation = 0;
		static UInt32 s_destroyPending = 0;
		static bool s_destroyPoll = false;
		static float s_configRetry = 0;
		static float s_bodyAuditTimer = 0;
		static UInt32 s_datumCursor = 0;

		constexpr float kMaxDatumLift = 12.0f;
		constexpr float kMaxDatumDrop = 12.0f;
		constexpr float kMaxDatumRecovery = 320.0f;
		constexpr float kTerrainBackedDatum = 64.0f;
		constexpr float kDatumProbeAbove = 512.0f;
		constexpr float kDatumConsensusTolerance = 12.0f;
		constexpr float kMaxHealth = 1600.0f;
		static float ProfileHealth(UInt32 profileForm)
		{
			const Config* profile = ProfileForForm(profileForm);
			return profile && std::isfinite(profile->hullHealth) && profile->hullHealth > 0
				? profile->hullHealth : kMaxHealth;
		}
		//layer 8 rays skip every hull by the 35/8 layer clear and still hit the world
		constexpr UInt32 kProbeFilter = 8;

		//a mid-air save's hull must keep its altitude for the ride resume
		static UInt32 s_resumeHullID = 0;
		void MarkResumeHull(UInt32 refID) { s_resumeHullID = refID; }

		static void ResetRideEnds();
		static void ResetAparts();

		struct SavedHull {
			UInt32 id, base, profile;
			float hp;
		};
		struct PendingRetirement {
			UInt32 id, base;
			uintptr_t address;
			float delay;
		};
		static std::vector<PendingRetirement> s_beforeRetirement;
		static std::vector<SavedHull> s_beforeLoad;
		static bool s_loadingHulls;

		void BeginLoad()
		{
			if (s_loadingHulls) return;
			s_loadingHulls = true;
			auto remember = [](UInt32 id, float delay) {
				TESForm* form = LookupForm(id);
				if (!form || !form->IsActor()) return;
				auto* ref = static_cast<TESObjectREFR*>(form);
				if (ref->baseForm && !ref->IsDeleted())
					s_beforeRetirement.push_back({id, ref->baseForm->refID, (uintptr_t)ref, delay});
			};
			for (UInt32 id : s_condemned) remember(id, -1);
			for (const auto& [id, delay] : s_doomed) remember(id, delay);
			s_beforeLoad.reserve(s_hulls.size());
			for (const auto& [id, state] : s_hulls) {
				TESForm* form = LookupForm(id);
				auto* ref = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
				if (ref && ref->baseForm && !ref->IsDeleted())
					s_beforeLoad.push_back({id, ref->baseForm->refID, state.profileForm, state.hp});
			}
		}

		void OnPostLoad(bool succeeded)
		{
			if (!s_loadingHulls) return;
			s_loadingHulls = false;
			if (!succeeded) {
				Reset();
				//a failed load advances the world generation even when the original references survive
				for (const auto& row : s_beforeRetirement) {
					TESForm* form = LookupForm(row.id);
					if ((uintptr_t)form != row.address || !form->IsActor()) continue;
					auto* ref = static_cast<TESObjectREFR*>(form);
					if (ref->IsDeleted() || !ref->baseForm || ref->baseForm->refID != row.base) continue;
					if (row.delay < 0) s_condemned.insert(row.id);
					else if (ref->GetDisabled()) s_doomed[row.id] = row.delay;
				}
				for (const SavedHull& row : s_beforeLoad) {
					TESForm* form = LookupForm(row.id);
					auto* ref = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
					if (ref && !ref->IsDeleted() && ref->baseForm && ref->baseForm->refID == row.base)
						ImportHull(row.id, row.profile, row.hp, 0, HullPersistence::kRecordVersion);
				}
			}
			s_beforeLoad.clear();
			s_beforeRetirement.clear();
		}

		void Reset()
		{
			++s_bumpGeneration;
			s_resumeHullID = 0;
			s_hulls.clear();
			s_pendingCfg.clear();
			s_condemned.clear();
			s_migratedHull.clear();
			s_doomed.clear();
			HkClearBumpedHullFilters();
			s_bumped.clear();
			s_datumSyncAudits.clear();
			ResetRideEnds();
			ResetAparts();
			s_pendingActivation = 0;
			s_destroyPending = 0;
			s_destroyPoll = false;
			s_configRetry = 0;
			s_bodyAuditTimer = 0;
		}

		//detection lists, combat groups and the compass walk still hold a live
		//actor the frame it dies, hard deleting one crashes UpdateCompass. retire
		//it first and delete once the engine has let go
		static void RetireCreature(Actor* veh)
		{
			if (!veh) return;
			VehicleReference original(veh);
			if (veh->isInCombat || veh->combatTarget) veh->StopCombat(nullptr);
			if (!original.Get()) return;
			((void(__thiscall*)(TESObjectREFR*))kAddr_RefrDisable)(veh);
			if (!original.Get() || !veh->GetDisabled()) return;
			ForgetVehicleRef(original.id);
			if (original.Get() && veh->GetDisabled()) s_doomed[original.id] = 2.0f;
		}

		//layer 8 rays pass through the landscape heightfield, only statics come
		//back, so ground questions over open dirt need the walker's layer 37
		UInt32 WalkerProbeFilter()
		{
			UInt32 filter = kProbeFilter;
			if (PlayerCharacter* pc = PlayerCharacter::GetSingleton()) {
				UInt32 wfi = 0;
				((UInt32*(__thiscall*)(Actor*, UInt32*))kAddr_GetActorFilterInfo)(pc, &wfi);
				filter = (wfi & 0xFFFF0000) | 37;
			}
			return filter;
		}

		struct GearBinding
		{
			NiControllerManager* manager = nullptr;
			NiControllerSequence* clips[kGearClipCount] = {};
			const char* failure = "manager";
			int badClip = -1;
			int badJoint = -1;
		};

		static bool BindGear(NiAVObject* root, GearBinding& out)
		{
			constexpr int kMaxRootControllers = 8;
			NiTimeController* controller = root->m_controller;
			for (int i = 0; controller && i < kMaxRootControllers; i++, controller = controller->nextCtrl) {
				out.manager = controller->GetControllerManager();
				if (out.manager) break;
			}
			if (!out.manager || out.manager->target != root
				|| out.manager->sequences.firstFreeEntry != kGearClipCount
				|| out.manager->sequences.numObjs != kGearClipCount
				|| !out.manager->seqStrMap.BucketCount())
				return false;
			static const char* names[kGearClipCount] = { "Forward", "Backward", "Left", "Right" };
			//the mesh declares its gear joints, the four clips must agree on them in order
			NiControllerSequence* first = out.manager->GetSequenceByName(names[0]);
			const UInt32 kGearJointCount = first ? first->numControlledBlocks : 0;
			if (!kGearJointCount || !first->idTags) return false;
			for (int i = 0; i < kGearClipCount; i++) {
				out.failure = "sequence data";
				out.badClip = i;
				NiControllerSequence* seq = out.manager->GetSequenceByName(names[i]);
				out.clips[i] = seq;
				if (!seq || seq->manager != out.manager || seq->numControlledBlocks != kGearJointCount
					|| !seq->controlledBlocks || !seq->idTags || seq->unk6C
					|| seq->frequency != 1.0f || seq->beginKeyTime != 0
					|| seq->endKeyTime != (i < kGearDown ? VertibirdGear::kTravelSeconds : 1.0f)
					|| seq->cycleType != (i < kGearDown
						? NiControllerSequence::kCycle_Clamp : NiControllerSequence::kCycle_Loop))
					return false;
				for (UInt32 j = 0; j < seq->numControlledBlocks; j++) {
					out.failure = "joint binding";
					out.badJoint = j;
					const char* node = seq->idTags[j].m_kAVObjectName;
					const char* joint = first->idTags[j].m_kAVObjectName;
					if (!node || !joint || strcmp(node, joint) || !seq->controlledBlocks[j].interpolator
						|| !seq->controlledBlocks[j].controller
						|| !seq->controlledBlocks[j].blendInterpolator) return false;
				}
			}
			return true;
		}

		static int ActiveGear(const GearBinding& binding)
		{
			int active = -1;
			for (int i = 0; i < kGearClipCount; i++) {
				UInt32 state = binding.clips[i]->state;
				if (state == NiControllerSequence::kState_TransDest) return i;
				if (state == NiControllerSequence::kState_Animating
					|| state == NiControllerSequence::kState_EaseIn) active = i;
			}
			return active;
		}

		bool ReadGearStatus(UInt32 hullID, GearStatus& status)
		{
			status = GearStatus();
			auto it = s_hulls.find(hullID);
			if (it == s_hulls.end()) return false;
			const GearState& gear = it->second.gear;
			status.available = gear.available;
			status.down = gear.down;
			status.moving = gear.moving;
			status.posed = gear.observed >= 0;
			status.desiredDown = gear.policy.down;
			status.mode = gear.policy.mode;
			return status.available;
		}

		VertibirdGear::Mode CycleGearOverride(UInt32 hullID)
		{
			auto it = s_hulls.find(hullID);
			if (it == s_hulls.end() || !it->second.gear.available) return VertibirdGear::kAuto;
			VertibirdGear::Mode mode = VertibirdGear::Cycle(it->second.gear.policy);
			Log("vertibird gear %08X: override %s", hullID,
				mode == VertibirdGear::kAuto ? "auto" : mode == VertibirdGear::kDown ? "down" : "up");
			return mode;
		}

		float GearMinimumGap(UInt32 hullID, bool* lockedDown)
		{
			if (lockedDown) *lockedDown = false;
			auto it = s_hulls.find(hullID);
			if (it == s_hulls.end()) return 0;
			const GearState& gear = it->second.gear;
			if (lockedDown) *lockedDown = gear.available && gear.down && !gear.moving;
			return VertibirdGear::MinimumGap(gear.available, gear.down, gear.moving, gear.scale);
		}

		static bool PlayGear(const GearBinding& binding, int source, int dest, float frame)
		{
			constexpr int kGearPriority = 85;
			NiControllerSequence* seq = binding.clips[dest];
			if (source == dest) return true;
			if (seq->state != NiControllerSequence::kState_Inactive) return false;
			bool ok = source < 0 ? seq->Activate(kGearPriority, true, 1.0f, 0)
				: binding.clips[source]->StartBlend(seq, 0.08f, frame, kGearPriority, 1.0f, 1.0f);
			if (ok) binding.manager->flags |= NiTimeController::kCtrlFlag_Active_Mask;
			return ok;
		}

		//the collector-based ProbeGround silently returns nothing at spots where a
		//plain closest-hit ray sees the terrain fine, so ground questions here ride
		//ProbeRay and pierce self and actor hits
		struct DatumRayTrace
		{
			float top = 0, bottom = 0, ground = 0;
			NiVector3 normal = { 0, 0, 0 };
			UInt32 ownerRef = 0, ownerBase = 0;
			UInt8* body = nullptr;
			int casts = 0, pierces = 0;
		};

		struct DatumProbeSet
		{
			bool sampled = false;
			float x[5] = {};
			float y[5] = {};
			float ground[5] = {};
			float normalZ[5] = {};
			bool hit[5] = {};
			DatumRayTrace trace[5];
		};

		static bool RayGroundZ(float x, float y, float zStart, TESObjectREFR* ignore,
			float* outZ, float above = 120.0f, UInt8* ignoreBody = nullptr,
			DatumRayTrace* trace = nullptr, bool parkedSupport = false)
		{
			if (!outZ) return false;
			if (trace) *trace = DatumRayTrace();
			if (parkedSupport && (!std::isfinite(x) || !std::isfinite(y)
				|| !std::isfinite(zStart) || !std::isfinite(above))) return false;
			UInt32 filter = WalkerProbeFilter();
			float top = zStart + above;
			float bottom = zStart - 350.0f;
			if (trace) { trace->top = top; trace->bottom = bottom; }
			for (int pierce = 0; pierce < 5; pierce++) {
				float span = top - bottom;
				if (span < 10.0f) return false;
				float frac = 1.0f;
				UInt32 hitActor = 0;
				TESObjectREFR* owner = nullptr;
				UInt8* hitBody = nullptr;
				NiVector3 normal = { 0, 0, 0 };
				if (trace) trace->casts++;
				if (!ProbeRay(x, y, top, x, y, bottom, filter, &frac,
					&hitActor, &owner, nullptr, &hitBody, &normal, !parkedSupport))
					return false;
				if (parkedSupport && (!std::isfinite(frac) || frac < 0 || frac > 1)) return false;
				float z = top - frac * span;
				bool transientSupport = parkedSupport && owner
					&& (IsHull(owner->refID) || (owner->baseForm && ProfileForForm(owner->baseForm->refID)));
				if (parkedSupport) {
					constexpr UInt8 kRigidBodyType = 1;
					hkpWorldObject* object = (hkpWorldObject*)hitBody;
					transientSupport |= !object || object->collisionType != kRigidBodyType
						|| ((hkpRigidBody*)object)->motion.type != hkpMotion::kMotionType_FixedRigid;
					float length = sqrtf(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
					transientSupport |= !std::isfinite(length) || length < 0.001f || normal.z / length < 0.5f;
				}
				if (hitActor || (owner && owner == ignore)
					|| (owner && owner->IsActor()) || (ignoreBody && hitBody == ignoreBody)
					|| transientSupport) {
					if (trace) trace->pierces++;
					top = z - 2.0f;
					continue;
				}
				*outZ = z;
				if (trace) {
					trace->ground = z;
					trace->normal = normal;
					trace->body = hitBody;
					trace->ownerRef = owner ? owner->refID : 0;
					trace->ownerBase = owner && owner->baseForm ? owner->baseForm->refID : 0;
				}
				return true;
			}
			return false;
		}

		static void UpdateGear(TESObjectREFR* hull, NiAVObject* root, UInt8* body,
			HullState& state, bool motionOwner, float dt)
		{
			GearState& gear = state.gear;
			if (!hull || !root || !body || !((hkpWorldObject*)body)->pWorld) {
				gear = GearState();
				return;
			}
			if (gear.rootToken != (UInt32)root) {
				gear = GearState();
				gear.rootToken = (UInt32)root;
			}
			if (!std::isfinite(root->m_transformWorld.scale) || root->m_transformWorld.scale <= 0) {
				gear.available = false;
				return;
			}
			if (gear.retry > 0) {
				gear.retry -= dt;
				return;
			}
			GearBinding binding;
			if (!BindGear(root, binding)) {
				gear.available = false;
				gear.retry = 5.0f;
				if (!gear.warned)
					Log("vertibird gear %08X: unavailable %s clip %d joint %d manager %p",
						hull->refID, binding.failure, binding.badClip, binding.badJoint, binding.manager);
				gear.warned = true;
				return;
			}
			bool fresh = !gear.available || gear.managerToken != (UInt32)binding.manager;
			if (fresh) {
				gear.managerToken = (UInt32)binding.manager;
				gear.available = true;
				gear.warned = false;
				gear.observed = -1;
				gear.moving = false;
				gear.down = false;
				gear.datumQueued = false;
				Log("vertibird gear %08X: bound root %p manager %p", hull->refID, root, binding.manager);
			}
			gear.scale = root->m_transformWorld.scale;
			VertibirdGear::Input input;
			input.scale = gear.scale;
			VehicleSessionState* bank = SessionForVehicle(hull->refID);
			if (bank && bank->flightAuthority && bank->flight.proxyRefID == hull->refID) {
				const FlightPlanner::State& flight = bank->flight;
				input.support = flight.supportEverSeen && flight.supportAge <= FlightPlanner::kSupportGraceSeconds;
				input.gap = flight.supportGap;
				input.speed = sqrtf(flight.snap.velocity.x * flight.snap.velocity.x
					+ flight.snap.velocity.y * flight.snap.velocity.y);
				input.verticalSpeed = flight.snap.velocity.z;
				input.verticalCommand = flight.snap.verticalCommand;
				input.powered = bank->engineDemand.running;
			}
			else if (!motionOwner && (!gear.datumQueued || gear.observed < 0)) {
				float ground = 0;
				DatumRayTrace trace;
				const NiVector3& pos = root->m_transformWorld.translate;
				input.support = RayGroundZ(pos.x, pos.y, pos.z, hull, &ground,
					120.0f, body, &trace) && trace.normal.z >= FlightPlanner::kSupportMinNormalZ;
				input.gap = pos.z - ground;
			}
			int active = ActiveGear(binding);
			if (active < 0) {
				//unknown support leaves the mesh's bind pose alone until a real datum arrives
				if (!VertibirdGear::Valid(input)) return;
				int hold = VertibirdGear::InitialDown(input) ? kGearDown : kGearUp;
				if (!PlayGear(binding, -1, hold, 0)) return;
				active = hold;
			}
			if (active != gear.observed) {
				gear.observed = active;
				gear.progress = -1;
				gear.stalled = 0;
				gear.moving = active < kGearDown;
				gear.down = active == kGearDown;
				VertibirdGear::Adopt(gear.policy, active == kGearDeploy || gear.down);
				Log("vertibird gear %08X: observed %s gap %.1f valid %u speed %.1f vz %.1f",
					hull->refID, gear.moving ? (gear.policy.down ? "deploying" : "retracting")
						: gear.down ? "locked down" : "locked up",
					input.gap, input.support ? 1u : 0u, input.speed, input.verticalSpeed);
			}
			NiControllerSequence* seq = binding.clips[active];
			if (gear.moving) {
				if (seq->lastScaledTime != gear.progress) {
					gear.progress = seq->lastScaledTime;
					gear.stalled = 0;
				}
				else {
					float before = gear.stalled;
					gear.stalled += dt;
					if (before < 8.0f && gear.stalled >= 8.0f)
						Log("vertibird gear %08X: animation stalled clip %d state %u time %.3f flags %04X",
							hull->refID, active, seq->state, seq->lastScaledTime, binding.manager->flags);
				}
			}
			if (gear.moving && seq->state == NiControllerSequence::kState_Animating
				&& std::isfinite(seq->lastScaledTime)
				&& seq->lastScaledTime >= VertibirdGear::kTravelSeconds - 0.001f) {
				int hold = active == kGearDeploy ? kGearDown : kGearUp;
				if (PlayGear(binding, active, hold, 0)) {
					gear.moving = false;
					gear.down = hold == kGearDown;
					gear.observed = hold;
					VertibirdGear::Adopt(gear.policy, gear.down);
					Log("vertibird gear %08X: locked %s", hull->refID, gear.down ? "down" : "up");
				}
				return;
			}
			if (gear.down && !gear.datumQueued && !motionOwner && hull->refID != s_resumeHullID
				&& VertibirdGear::Valid(input) && input.gap < 60.0f * input.scale) {
				state.datumPending = true;
				state.datumRetryWait = 0;
				gear.datumQueued = true;
			}
			VertibirdGear::Request request = VertibirdGear::Update(gear.policy, input, dt);
			if (request == VertibirdGear::kHold || seq->state != NiControllerSequence::kState_Animating) return;
			bool down = request == VertibirdGear::kDeploy;
			float up = active == kGearUp ? 1.0f : 0;
			if (gear.moving) {
				if (!std::isfinite(seq->lastScaledTime) || seq->lastScaledTime < 0
					|| seq->lastScaledTime > VertibirdGear::kTravelSeconds) return;
				up = seq->lastScaledTime / VertibirdGear::kTravelSeconds;
				if (active == kGearDeploy) up = 1.0f - up;
			}
			float frame = (down ? 1.0f - up : up) * VertibirdGear::kTravelSeconds;
			if (PlayGear(binding, active, down ? kGearDeploy : kGearRetract, frame)) {
				VertibirdGear::Adopt(gear.policy, down);
				gear.moving = true;
				gear.down = false;
				gear.warned = false;
				Log("vertibird gear %08X: %s reason %s gap %.1f speed %.1f vz %.1f cmd %.1f frame %.2f",
					hull->refID, down ? "deploy" : "retract", gear.policy.mode != VertibirdGear::kAuto
						? "manual" : down ? "approach" : "takeoff/cruise",
					input.gap, input.speed, input.verticalSpeed, input.verticalCommand, frame);
			}
			else if (!gear.warned) {
				Log("vertibird gear %08X: native transition refused %d -> %s", hull->refID, active,
					down ? "down" : "up");
				gear.warned = true;
			}
		}

		static UInt32 DatumProfileForm(TESObjectREFR* hull)
		{
			auto it = hull ? s_hulls.find(hull->refID) : s_hulls.end();
			return it != s_hulls.end() ? it->second.profileForm : 0;
		}

		bool LandHeight(TESObjectREFR* hull, float x, float y, float* outZ)
		{
			TESObjectCELL* cell = hull ? hull->parentCell : nullptr;
			if (!cell || cell->IsInterior() || !cell->worldSpace || !outZ) return false;
			TES* tes = TES::GetSingleton();
			NiPoint2 point = {x, y};
			return tes && tes->GetTerrainHeight(&point, outZ) && std::isfinite(*outZ);
		}

		static bool DatumTerrainHeight(TESObjectREFR* hull, float* outZ)
		{
			return hull && LandHeight(hull, hull->position.x, hull->position.y, outZ);
		}

		static void LogDatumAttempt(TESObjectREFR* hull, const char* result,
			float groundZ, float delta, const DatumRayTrace& trace,
			const OneBodyPolicy::DatumConsensus& consensus, int casts, int pierces,
			const DatumProbeSet* probes)
		{
			float terrainZ = 0;
			bool terrain = DatumTerrainHeight(hull, &terrainZ);
			Log("onebody: datum %s ref %08X base %08X profile %08X refZ %.1f ground %.1f delta %.1f ray %.1f..%.1f casts/pierces %d/%d normalZ %.3f owner %08X/%08X body %p consensus %d/%d spread %.1f terrain %u/%.1f",
				result, hull ? hull->refID : 0,
				hull && hull->baseForm ? hull->baseForm->refID : 0,
				DatumProfileForm(hull), hull ? hull->position.z : 0,
				groundZ, delta, trace.top, trace.bottom, casts, pierces,
				trace.normal.z, trace.ownerRef, trace.ownerBase, trace.body,
				consensus.agreeing, consensus.hits, consensus.spread,
				terrain ? 1 : 0, terrainZ);
			if (!probes || !probes->sampled) return;
			const char* names[5] = { "centre", "front", "rear", "left", "right" };
			for (int sample = 0; sample < 5; sample++) {
				const DatumRayTrace& ray = probes->trace[sample];
				Log("onebody: datum sample ref %08X %s xy %.1f/%.1f hit %u ground %.1f normalZ %.3f owner %08X/%08X body %p ray %.1f..%.1f casts/pierces %d/%d",
					hull ? hull->refID : 0, names[sample],
					probes->x[sample], probes->y[sample],
					probes->hit[sample] ? 1u : 0u, probes->ground[sample],
					probes->normalZ[sample], ray.ownerRef, ray.ownerBase,
					ray.body, ray.top, ray.bottom, ray.casts, ray.pierces);
			}
		}

		static OneBodyPolicy::DatumRetryState RecordDatumResult(HullState& state,
			OneBodyPolicy::ParkedDatumResult result)
		{
			OneBodyPolicy::DatumRetryState retry = OneBodyPolicy::NextDatumRetry(
				result, state.datumFailures);
			state.datumResult = result;
			state.datumPending = retry.pending;
			state.datumFailures = retry.failures;
			state.datumRetryWait = retry.wait;
			return retry;
		}

		static void LogDatumSync(UInt32 refID, TESObjectREFR* hull,
			const char* stage, float targetZ)
		{
			UInt8* worldObj = nullptr;
			NiAVObject* root = nullptr;
			UInt8* body = hull ? HkResolveBody(hull, &worldObj, &root) : nullptr;
			bhkNiCollisionObject* collision = root ? root->m_collisionObject : nullptr;
			NiAVObject* parent = root ? root->m_parent : nullptr;
			hkVector4 hkPos(0, 0, 0, 0);
			if (worldObj) ((bhkRigidBody*)worldObj)->GetPosition(&hkPos);
			Log("onebody: datum sync %s ref %08X frame %u targetZ %.2f ref %.2f/%.2f/%.2f rootLocal %.2f/%.2f/%.2f s%.3f rootWorld %.2f/%.2f/%.2f s%.3f parent %p z/s %.2f/%.3f hk %.2f/%.2f/%.2f motion %u root %p collision %p wrapper %p body %p",
				stage, refID, DrivablesFrame(), targetZ,
				hull ? hull->position.x : 0, hull ? hull->position.y : 0,
				hull ? hull->position.z : 0,
				root ? root->m_transformLocal.translate.x : 0,
				root ? root->m_transformLocal.translate.y : 0,
				root ? root->m_transformLocal.translate.z : 0,
				root ? root->m_transformLocal.scale : 0,
				root ? root->m_transformWorld.translate.x : 0,
				root ? root->m_transformWorld.translate.y : 0,
				root ? root->m_transformWorld.translate.z : 0,
				root ? root->m_transformWorld.scale : 0,
				parent,
				parent ? parent->m_transformWorld.translate.z : 0,
				parent ? parent->m_transformWorld.scale : 0,
				hkPos.x * kGameUnitsPerHavok,
				hkPos.y * kGameUnitsPerHavok,
				hkPos.z * kGameUnitsPerHavok,
				body ? ((hkpRigidBody*)body)->motion.type : UINT_MAX,
				root, collision, worldObj, body);
		}

		static void UpdateDatumSyncAudits()
		{
			UInt32 frame = DrivablesFrame();
			for (auto it = s_datumSyncAudits.begin(); it != s_datumSyncAudits.end();) {
				if (frame < it->second.nextFrame) { ++it; continue; }
				TESForm* form = LookupForm(it->first);
				TESObjectREFR* hull = form && form->typeID == kFormType_TESObjectREFR
					? (TESObjectREFR*)form : nullptr;
				LogDatumSync(it->first, hull,
					it->second.sample == 1 ? "frame1" : "frame2", it->second.targetZ);
				if (it->second.sample >= 2) it = s_datumSyncAudits.erase(it);
				else {
					it->second.sample++;
					it->second.nextFrame = frame + 1;
					++it;
				}
			}
		}

		static bool SuspensionDatumRay(float x, float y, float zStart, float axleZ,
			TESObjectREFR* hull, UInt8* ignoreBody, float& ground,
			NiVector3& normal, DatumRayTrace& trace, bool nativeTyres)
		{
			trace = DatumRayTrace();
			float top = zStart + kDatumProbeAbove;
			float bottom = zStart - 1200.0f;
			trace.top = top;
			trace.bottom = bottom;
			UInt32 filter = WalkerProbeFilter();
			for (int pierce = 0; pierce < 8; pierce++) {
				float span = top - bottom;
				if (span < 10.0f) return false;
				float fraction = 1.0f;
				UInt32 hitActor = 0;
				TESObjectREFR* owner = nullptr;
				UInt8* hitBody = nullptr;
				NiVector3 hitNormal = {};
				trace.casts++;
				if (!ProbeRay(x, y, top, x, y, bottom, filter, &fraction,
					&hitActor, &owner, nullptr, &hitBody, &hitNormal))
					return false;
				float hitZ = top - fraction * span;
				bool rigid = hitBody && ((hkpWorldObject*)hitBody)->collisionType == 1;
				bool fixed = rigid && ((hkpRigidBody*)hitBody)->motion.type
					== hkpMotion::kMotionType_FixedRigid;
				float normalLength = sqrtf(hitNormal.x * hitNormal.x
					+ hitNormal.y * hitNormal.y + hitNormal.z * hitNormal.z);
				float normalZ = normalLength > 0.001f ? hitNormal.z / normalLength : -1.0f;
				if (hitActor || (owner && (owner == hull || owner->IsActor()))
					|| hitBody == ignoreBody || !(nativeTyres ? rigid : fixed) || normalZ < 0.5f
					|| hitZ > axleZ) {
					trace.pierces++;
					top = hitZ - 2.0f;
					continue;
				}
				ground = hitZ;
				normal = { hitNormal.x / normalLength,
					hitNormal.y / normalLength, hitNormal.z / normalLength };
				trace.ground = hitZ;
				trace.normal = normal;
				trace.body = hitBody;
				trace.ownerRef = owner ? owner->refID : 0;
				trace.ownerBase = owner && owner->baseForm ? owner->baseForm->refID : 0;
				return true;
			}
			return false;
		}

		static OneBodyPolicy::ParkedDatumResult ApplySuspensionParkedDatum(
			TESObjectREFR* hull, UInt8* body, NiAVObject* root,
			const Config& profile, bool logFailure)
		{
			using namespace SuspensionContactShadow;
			const float* matrix = &root->m_transformWorld.rotate.cr[0][0];
			float scale = root->m_transformWorld.scale;
			if (!Finite(scale) || scale <= 0.01f)
				return OneBodyPolicy::kParkedDatumMiss;
			for (int i = 0; i < 9; i++)
				if (!Finite(matrix[i])) return OneBodyPolicy::kParkedDatumMiss;
			Vec3 shell = { root->m_transformWorld.translate.x,
				root->m_transformWorld.translate.y, root->m_transformWorld.translate.z };
			Vec3 droop = DroopPerUnit(matrix, scale);
			float front = EffectiveDynamicsFrontDistance(profile);
			float rear = EffectiveDynamicsRearDistance(profile);
			float halfTrack = EffectiveDynamicsHalfTrack(profile);
			float delta[4] = {};
			float required[4] = {};
			float ground[4] = {};
			float maximumDelta = -FLT_MAX;
			float minimumGround = FLT_MAX, maximumGround = -FLT_MAX;
			for (int w = 0; w < 4; w++) {
				float radius = w < 2 ? profile.wheelRadF : profile.wheelRadR;
				float halfWidth = w < 2
					? profile.wheelHalfWidthF : profile.wheelHalfWidthR;
				float rest = w < 2 ? profile.restLenF : profile.restLenR;
				float forward = w < 2 ? front : -rear;
				float axleHalfTrack = AxleHalfTrack(w, halfTrack,
					profile.suspensionHalfTrackF, profile.suspensionHalfTrackR);
				float left = (w & 1) ? -axleHalfTrack : axleHalfTrack;
				Vec3 hardpoint = { forward, left, rest + radius };
				Vec3 hardpointWorld = TransformPoint(shell, matrix, scale, hardpoint);
				Vec3 centreAtRest = Add(hardpointWorld, Scale(droop, rest));
				Vec3 samples[kSampleCount];
				float longitudinal = TyrePatch::HalfLength(radius, profile.hkPatchFraction);
				if (!BuildLocalSamples(radius, halfWidth, longitudinal, 0, samples))
					return OneBodyPolicy::kParkedDatumMiss;
				Candidate candidates[kSampleCount];
				for (int sample = 0; sample < kSampleCount; sample++) {
					Vec3 pointAtZero = TransformPoint(shell, matrix, scale,
						Add(hardpoint, samples[sample]));
					Vec3 pointAtRest = Add(pointAtZero, Scale(droop, rest));
					float hitZ = 0;
					NiVector3 hitNormal = {};
					DatumRayTrace trace;
					if (!SuspensionDatumRay(pointAtRest.x, pointAtRest.y,
						pointAtRest.z, centreAtRest.z, hull, body,
						hitZ, hitNormal, trace, profile.nativeTyreCollision))
						continue;
					Candidate& candidate = candidates[sample];
					candidate.sample = (Sample)sample;
					candidate.hitPoint = { pointAtRest.x, pointAtRest.y, hitZ };
					if (!SolveRequiredLength(pointAtZero, droop, candidate.hitPoint,
						{ hitNormal.x, hitNormal.y, hitNormal.z },
						candidate.requiredLength, candidate.contactPoint,
						candidate.normal, candidate.normalTravelPerUnit))
						continue;
					candidate.valid = true;
				}
				Selection selected = Select(candidates, kSampleCount, Previous());
				if (selected.index < 0) {
					if (logFailure)
						Log("onebody: suspension datum missed ref %08X wheel %d",
							hull->refID, w);
					return OneBodyPolicy::kParkedDatumMiss;
				}
				const Candidate& contact = candidates[selected.index];
				required[w] = contact.requiredLength;
				ground[w] = contact.hitPoint.z;
				if (!ParkedRootDelta(rest, contact.requiredLength,
					contact.normalTravelPerUnit, contact.normal.z, delta[w]))
					return OneBodyPolicy::kParkedDatumMiss;
				if (delta[w] > maximumDelta) maximumDelta = delta[w];
				if (ground[w] < minimumGround) minimumGround = ground[w];
				if (ground[w] > maximumGround) maximumGround = ground[w];
			}
			float targetZ = hull->position.z + maximumDelta;
			if (!Finite(targetZ) || maximumDelta > kMaxDatumRecovery
				|| maximumDelta < -kMaxDatumDrop) {
				if (logFailure)
					Log("onebody: suspension datum unsafe ref %08X delta %.2f ground spread %.2f",
						hull->refID, maximumDelta, maximumGround - minimumGround);
				return OneBodyPolicy::kParkedDatumUnsafe;
			}
			if (maximumDelta > kMaxDatumLift) {
				float terrainZ = 0;
				float meanGround = (ground[0] + ground[1] + ground[2] + ground[3]) * 0.25f;
				bool terrain = DatumTerrainHeight(hull, &terrainZ);
				if (!OneBodyPolicy::LargeDatumCorroborated(maximumDelta, terrain,
					terrainZ, meanGround, kTerrainBackedDatum,
					kDatumConsensusTolerance)) {
					if (logFailure)
						Log("onebody: suspension datum uncorroborated ref %08X delta %.2f terrain %u/%.2f ground %.2f",
							hull->refID, maximumDelta, terrain ? 1 : 0,
							terrainZ, meanGround);
					return OneBodyPolicy::kParkedDatumUnsafe;
				}
			}
			Log("onebody: suspension datum ref %08X root %.2f -> %.2f delta %.2f L %.2f/%.2f/%.2f/%.2f wheelDelta %.2f/%.2f/%.2f/%.2f ground %.2f/%.2f/%.2f/%.2f",
				hull->refID, hull->position.z, targetZ, maximumDelta,
				required[0], required[1], required[2], required[3],
				delta[0], delta[1], delta[2], delta[3],
				ground[0], ground[1], ground[2], ground[3]);
			if (fabsf(maximumDelta) > (profile.nativeTyreCollision ? 0.01f : 1.5f)) {
				NiVector3 position = hull->position;
				position.z = targetZ;
				LogDatumSync(hull->refID, hull, "before-authority", targetZ);
				UInt32 setLocation = ThisCall<UInt32>(kAddr_SetLocationOnReference,
					hull, &position);
				ThisCall<void>(kAddr_NiNodeSetLocalTranslate, root, &position);
				UpdateSceneObject((UInt8*)root);
				LogDatumSync(hull->refID, hull, "immediate-authority", targetZ);
				DatumSyncAudit audit;
				audit.targetZ = targetZ;
				audit.nextFrame = DrivablesFrame() + 1;
				s_datumSyncAudits[hull->refID] = audit;
				Log("onebody: hull %08X suspension datum corrected %.2f setloc %u",
					hull->refID, maximumDelta, setLocation);
			}
			return OneBodyPolicy::kParkedDatumAccepted;
		}

		//a hull with no road solver rests lower by the mean flat drop of its rigged tyres
		static float ParkedTyreDrop(NiAVObject* root)
		{
			float total = 0;
			int rigged = 0;
			for (int w = 0; w < 6; w++) {
				NiNode* rig = PuncturedTyre::FindOnVehicle(root, w);
				NiNode* wheel = rig ? rig->m_parent : nullptr;
				if (!wheel) continue;
				float drop = PuncturedTyre::CurrentDrop(wheel) * wheel->m_transformWorld.scale;
				if (std::isfinite(drop) && drop > 0) total += drop;
				rigged++;
			}
			return rigged ? total / rigged : 0;
		}

		static OneBodyPolicy::ParkedDatumResult ApplyParkedDatum(TESObjectREFR* hull,
			UInt8* worldObj, UInt8* body, NiAVObject* root, bool logFailure)
		{
			if (!hull || !worldObj || !body || !root || CarCrush::IsClaiming(hull->refID))
				return OneBodyPolicy::kParkedDatumMiss;
			if (((hkpRigidBody*)body)->motion.type
				!= hkpMotion::kMotionType_KeyframedRigid) {
				if (logFailure)
					Log("onebody: datum deferred ref %08X motion %u, root does not own body",
						hull->refID, ((hkpRigidBody*)body)->motion.type);
				return OneBodyPolicy::kParkedDatumMiss;
			}
			UInt32 profileForm = DatumProfileForm(hull);
			Config* profile = profileForm ? ProfileForForm(profileForm) : nullptr;
			//a moored hull keeps its water pose; ground datum would sink it to the riverbed
			if (profile && profile->boat) return OneBodyPolicy::kParkedDatumUnchanged;
			if (profile && profile->fixedWing) {
				const auto* plane = Plane::Get(hull->refID);
				if (plane && plane->gear < .99f) return OneBodyPolicy::kParkedDatumUnchanged;
			}
			if (profile && profile->nativeTyreCollision)
				return ApplySuspensionParkedDatum(hull, body, root, *profile, logFailure);
			bool resting = profile && RestingVehicle::Eligible(*profile) && PuncturedTyre::FindOnVehicle(root);
			if (resting) {
				RestingVehicle::SettleResult result;
				if (RestingVehicle::SettleParked(hull, *profile, &result, true))
					return OneBodyPolicy::kParkedDatumAccepted;
				if (result == RestingVehicle::SettleResult::Unsupported) return OneBodyPolicy::kParkedDatumUnsupported;
				if (result == RestingVehicle::SettleResult::Unchanged) return OneBodyPolicy::kParkedDatumUnchanged;
				//the road solver owns root height; a body-origin fallback cannot repair its datum
				return OneBodyPolicy::kParkedDatumMiss;
			}
			if (!resting && profile && PuncturedTyre::FindTruckRig(root))
				return PuncturedTyre::SettleParked(hull, *profile)
					? OneBodyPolicy::kParkedDatumAccepted : OneBodyPolicy::kParkedDatumMiss;
			if (profile && UsesSuspensionContactAuthority(*profile))
				return ApplySuspensionParkedDatum(hull, body, root, *profile, logFailure);
			float groundZ = 0;
			bool datumHit = false;
			DatumRayTrace centreTrace;
			int casts = 0, pierces = 0;
			for (int step = 0; step < 4 && !datumHit; step++) {
				DatumRayTrace stepTrace;
				datumHit = RayGroundZ(hull->position.x, hull->position.y,
					hull->position.z - 400.0f * step, hull, &groundZ,
					kDatumProbeAbove, body, &stepTrace, true);
				casts += stepTrace.casts;
				pierces += stepTrace.pierces;
				centreTrace = stepTrace;
			}
			OneBodyPolicy::DatumConsensus consensus;
			DatumProbeSet probes;
			if (!datumHit) {
				if (logFailure)
					LogDatumAttempt(hull, "miss", 0, 0, centreTrace,
						consensus, casts, pierces, nullptr);
				return OneBodyPolicy::kParkedDatumMiss;
			}
			auto gearHull = s_hulls.find(hull->refID);
			float restClearance = gearHull != s_hulls.end() && gearHull->second.gear.available
				? VertibirdGear::kRestGap * root->m_transformWorld.scale : kRestClearance;
			restClearance -= ParkedTyreDrop(root);
			float restZ = groundZ + restClearance;
			float delta = restZ - hull->position.z;
			if (delta > kMaxDatumLift) {
				probes.sampled = true;
				probes.x[0] = hull->position.x;
				probes.y[0] = hull->position.y;
				probes.ground[0] = groundZ;
				probes.normalZ[0] = centreTrace.normal.z;
				probes.hit[0] = true;
				probes.trace[0] = centreTrace;
				UInt32 profileForm = DatumProfileForm(hull);
				Config* profile = profileForm ? ProfileForForm(profileForm) : nullptr;
				float longitudinal = profile
					? (profile->dynamicsFrontDistance < profile->dynamicsRearDistance
						? profile->dynamicsFrontDistance : profile->dynamicsRearDistance) * 0.35f
					: 24.0f;
				float lateral = profile ? profile->dynamicsHalfTrack * 0.45f : 24.0f;
				if (longitudinal < 18.0f) longitudinal = 18.0f;
				else if (longitudinal > 60.0f) longitudinal = 60.0f;
				if (lateral < 14.0f) lateral = 14.0f;
				else if (lateral > 45.0f) lateral = 45.0f;
				float heading = hull->rotation.z + 1.57079633f;
				float forwardX = sinf(heading), forwardY = cosf(heading);
				float leftX = -forwardY, leftY = forwardX;
				float offsetX[5] = { 0, forwardX * longitudinal,
					-forwardX * longitudinal, leftX * lateral, -leftX * lateral };
				float offsetY[5] = { 0, forwardY * longitudinal,
					-forwardY * longitudinal, leftY * lateral, -leftY * lateral };
				for (int sample = 1; sample < 5; sample++) {
					DatumRayTrace sampleTrace;
					probes.x[sample] = hull->position.x + offsetX[sample];
					probes.y[sample] = hull->position.y + offsetY[sample];
					probes.hit[sample] = RayGroundZ(probes.x[sample], probes.y[sample],
						hull->position.z, hull, &probes.ground[sample],
						kDatumProbeAbove, body, &sampleTrace, true);
					probes.normalZ[sample] = sampleTrace.normal.z;
					probes.trace[sample] = sampleTrace;
					casts += sampleTrace.casts;
					pierces += sampleTrace.pierces;
				}
				consensus = OneBodyPolicy::ResolveDatumConsensus(probes.ground,
					probes.normalZ, probes.hit, 5, kDatumConsensusTolerance, 0.55f, 4);
				if (!consensus.accepted) {
					if (logFailure)
						LogDatumAttempt(hull, "unsafe", groundZ, delta, centreTrace,
							consensus, casts, pierces, &probes);
					return OneBodyPolicy::kParkedDatumUnsafe;
				}
				groundZ = consensus.ground;
				restZ = groundZ + restClearance;
				delta = restZ - hull->position.z;
				if (delta > kMaxDatumRecovery) {
					if (logFailure)
						LogDatumAttempt(hull, "unsafe-range", groundZ, delta,
							centreTrace, consensus, casts, pierces, &probes);
					return OneBodyPolicy::kParkedDatumUnsafe;
				}
				float terrainZ = 0;
				bool terrain = DatumTerrainHeight(hull, &terrainZ);
				if (!OneBodyPolicy::LargeDatumCorroborated(delta, terrain,
					terrainZ, groundZ, kTerrainBackedDatum,
					kDatumConsensusTolerance)) {
					if (logFailure)
						LogDatumAttempt(hull, "unsafe-terrain", groundZ, delta,
							centreTrace, consensus, casts, pierces, &probes);
					return OneBodyPolicy::kParkedDatumUnsafe;
				}
			}
			if (!OneBodyPolicy::DatumDropSafe(delta, kMaxDatumDrop)) {
				if (logFailure)
					LogDatumAttempt(hull, "unsafe-downward", groundZ, delta,
						centreTrace, consensus, casts, pierces,
						probes.sampled ? &probes : nullptr);
				return OneBodyPolicy::kParkedDatumUnsafe;
			}
			if (fabsf(delta) > 1.5f) {
				float priorZ = hull->position.z;
				LogDatumAttempt(hull, "accepted", groundZ, delta, centreTrace,
					consensus, casts, pierces, probes.sampled ? &probes : nullptr);
				LogDatumSync(hull->refID, hull, "before", restZ);
				NiVector3 position = hull->position;
				position.z = restZ;
				//the sdk setpos body is not linked and resets collision; parked state
				//already owns this body, so mirror only its ref/root/update sequence
				UInt32 setLocation = ThisCall<UInt32>(kAddr_SetLocationOnReference,
					hull, &position);
				ThisCall<void>(kAddr_NiNodeSetLocalTranslate, root, &position);
				UpdateSceneObject((UInt8*)root);
				LogDatumSync(hull->refID, hull, "immediate", restZ);
				DatumSyncAudit audit;
				audit.targetZ = restZ;
				audit.nextFrame = DrivablesFrame() + 1;
				s_datumSyncAudits[hull->refID] = audit;
				Log("onebody: hull %08X parked datum corrected %.2f from %.1f to %.1f setloc %u",
					hull->refID, restZ - priorZ, priorZ, restZ, setLocation);
			}
			return OneBodyPolicy::kParkedDatumAccepted;
		}

		static UInt32 ProfileFormForHullBase(UInt32 hullBaseID)
		{
			return VehicleProfiles::HullProfileForBase(hullBaseID);
		}

		bool RepairHull(UInt32 hullRefID)
		{
			return RepairHull(hullRefID, MaxHealth(hullRefID));
		}

		bool RepairHull(UInt32 hullRefID, float healthToRestore)
		{
			if (!std::isfinite(healthToRestore) || healthToRestore < 0) return false;
			if (CarCrush::IsClaiming(hullRefID)) return false;
			auto it = s_hulls.find(hullRefID);
			if (it == s_hulls.end() || it->second.crushed) return false;
			if (it->second.destroyPending && s_destroyPending) s_destroyPending--;
			it->second.destroyPending = false;
			float maximum = ProfileHealth(it->second.profileForm);
			float current = it->second.hp < 0 ? maximum : fminf(it->second.hp, maximum);
			it->second.hp = current + fminf(healthToRestore, fmaxf(maximum - current, 0));
			return true;
		}

		UInt32 HullCount()
		{
			return (UInt32)s_hulls.size();
		}

		UInt32 CopyHullRefs(UInt32 profileLow, UInt32* refs, UInt32 capacity)
		{
			if (!refs || !capacity) return 0;
			UInt32 count = 0;
			for (const auto& entry : s_hulls) {
				if (BuiltinVehicleLow(entry.second.profileForm) != profileLow || entry.second.hp <= 0) continue;
				refs[count++] = entry.first;
				if (count == capacity) break;
			}
			return count;
		}

		UInt32 CopyHullRefsForProfile(UInt32 profileForm, UInt32* refs, UInt32 capacity)
		{
			if (!refs || !capacity) return 0;
			UInt32 count = 0;
			for (const auto& entry : s_hulls) {
				if (entry.second.profileForm != profileForm || entry.second.hp <= 0) continue;
				refs[count++] = entry.first;
				if (count == capacity) break;
			}
			return count;
		}

		UInt32 CopyHullRefsAfter(UInt32 after, UInt32* refs, UInt32 capacity, bool includeDestroyed)
		{
			if (!refs || !capacity) return 0;
			UInt32 count = 0;
			for (auto it = s_hulls.upper_bound(after); it != s_hulls.end(); ++it) {
				if (!includeDestroyed && it->second.hp <= 0) continue;
				refs[count++] = it->first;
				if (count == capacity) break;
			}
			return count;
		}

		void GetHullRecord(UInt32 index, UInt32& hullID, UInt32& profileFormID, float& hp)
		{
			hullID = profileFormID = 0;
			hp = -1.0f;
			UInt32 i = 0;
			for (auto& kv : s_hulls)
				if (i++ == index) {
					hullID = kv.first;
					profileFormID = kv.second.profileForm;
					hp = kv.second.hp;
					return;
				}
		}

		//an unknown profile form is recoverable from the hull's own base form
		static UInt32 HealProfileForm(UInt32 hullID, UInt32 profileFormID)
		{
			if (profileFormID && LookupForm(profileFormID)) {
				UInt32 canonical = ProfileFormForHullBase(profileFormID);
				return canonical ? canonical : profileFormID;
			}
			TESForm* hf = LookupForm(hullID);
			TESObjectREFR* hull = hf && hf->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)hf : nullptr;
			if (hull && hull->baseForm)
				return ProfileFormForHullBase(hull->baseForm->refID);
			return profileFormID;
		}

		void ImportHull(UInt32 hullID, UInt32 profileFormID, float hp, UInt32 legacyActorID, UInt32 version)
		{
			if (!hullID) return;
			auto old = s_hulls.find(hullID);
			if (old != s_hulls.end() && old->second.destroyPending && s_destroyPending)
				s_destroyPending--;
			HullState st;
			st.profileForm = HealProfileForm(hullID, profileFormID);
			if (version < HullPersistence::kRecordVersion && ProfileForForm(st.profileForm))
				hp = HullPersistence::UpgradeHealth(version, BuiltinVehicleLow(st.profileForm), hp, ProfileHealth(st.profileForm));
			st.hp = hp;
			st.groundOnConfigure = true;
			st.destroyPending = hp >= 0 && hp < 1.0f;
			if (st.destroyPending) {
				s_destroyPending++;
				s_destroyPoll = true;
			}
			s_hulls[hullID] = st;
			s_pendingCfg.insert(hullID);
			if (legacyActorID) s_condemned.insert(legacyActorID);
		}

		void ImportPair(UInt32 creatureID, UInt32 hullID)
		{
			if (!creatureID || !hullID) return;
			auto old = s_hulls.find(hullID);
			if (old != s_hulls.end() && old->second.destroyPending && s_destroyPending)
				s_destroyPending--;
			HullState st;
			float actorMax = 0;
			TESForm* c = LookupForm(creatureID);
			if (c && c->IsActor()) {
				Actor* cr = (Actor*)c;
				if (cr->baseForm) st.profileForm = cr->baseForm->refID;
				st.hp = cr->GetDead() ? 0 : cr->avOwner.GetActorValue(kAVCode_Health);
				actorMax = cr->avOwner.GetBaseActorValue(kAVCode_Health);
			}
			st.profileForm = HealProfileForm(hullID, st.profileForm);
			if (ProfileForForm(st.profileForm))
				st.hp = HullPersistence::UpgradeHealth(1, BuiltinVehicleLow(st.profileForm), st.hp, ProfileHealth(st.profileForm), actorMax);
			st.destroyPending = st.hp >= 0 && st.hp < 1.0f;
			if (st.destroyPending) {
				s_destroyPending++;
				s_destroyPoll = true;
			}
			st.groundOnConfigure = true;
			s_hulls[hullID] = st;
			s_pendingCfg.insert(hullID);
			s_condemned.insert(creatureID);
			s_migratedHull[creatureID] = hullID;
			Log("onebody: legacy pair migrated, hull %08X registered, creature %08X condemned",
				hullID, creatureID);
		}

		UInt32 MigratedHullFor(UInt32 creatureID)
		{
			auto it = s_migratedHull.find(creatureID);
			return it == s_migratedHull.end() ? 0 : it->second;
		}

		UInt32 HullFor(UInt32 legacyRefID)
		{
			if (IsHull(legacyRefID)) return legacyRefID;
			auto it = s_migratedHull.find(legacyRefID);
			return it == s_migratedHull.end() ? 0 : it->second;
		}

		UInt32 ProfileFormForHull(UInt32 hullRefID)
		{
			auto it = s_hulls.find(hullRefID);
			return it == s_hulls.end() ? 0 : it->second.profileForm;
		}

		UInt32 ProfileFormForRef(TESObjectREFR* ref)
		{
			if (!ref || ref->IsActor() || !ref->baseForm) return 0;
			UInt32 profileForm = ProfileFormForHull(ref->refID);
			return profileForm ? profileForm
				: ProfileFormForHullBase(ref->baseForm->refID);
		}

		bool IsHull(UInt32 refID)
		{
			return s_hulls.count(refID) != 0;
		}

		float MaxHealth(UInt32 hullRefID)
		{
			return ProfileHealth(ProfileFormForHull(hullRefID));
		}

		float Health(UInt32 hullRefID)
		{
			auto it = s_hulls.find(hullRefID);
			if (it == s_hulls.end()) return 0;
			if (it->second.hp < 0) it->second.hp = ProfileHealth(it->second.profileForm);
			return it->second.hp;
		}

		float Damage(UInt32 hullRefID, float amount, bool allowFire)
		{
			auto it = s_hulls.find(hullRefID);
			if (it == s_hulls.end() || amount <= 0) return Health(hullRefID);
			if (it->second.hp < 0) it->second.hp = ProfileHealth(it->second.profileForm);
			float before = it->second.hp;
			if (allowFire) {
				amount *= KitFits::DamageScale(hullRefID);
				amount = PrepareHullFireDamage(hullRefID, it->second.profileForm,
					before, amount);
			}
			it->second.hp -= amount;
			if (it->second.hp < 0) it->second.hp = 0;
			if (before > 0 && it->second.hp <= 0 && !it->second.destroyPending) {
				QueueVehicleEvent(hullRefID, 0, 2);	//kVev_Wrecked
				it->second.destroyPending = true;
				s_destroyPending++;
				s_destroyPoll = true;
			}
			return it->second.hp;
		}

		bool CrushHull(UInt32 hullRefID)
		{
			auto it=s_hulls.find(hullRefID);
			if (it==s_hulls.end() || AnySessionDriving(hullRefID)) return false;
			bool alive=it->second.hp!=0;
			it->second.crushed=true;
			it->second.datumPending=false;
			it->second.hp=0;
			if (it->second.destroyPending) { it->second.destroyPending=false; if (s_destroyPending) --s_destroyPending; }
			if (alive) QueueVehicleEvent(hullRefID,0,2);
			return true;
		}
		UInt32 TakeDestroyedHulls(UInt32* hullRefIDs, UInt32 capacity)
		{
			if (!hullRefIDs || !capacity || !s_destroyPending || !s_destroyPoll) return 0;
			s_destroyPoll = false;
			UInt32 count = 0;
			for (auto& kv : s_hulls) {
				if (!kv.second.destroyPending || AnySessionDriving(kv.first)) continue;
				TESForm* form = LookupForm(kv.first);
				if (!form || form->typeID != kFormType_TESObjectREFR
					|| !((TESObjectREFR*)form)->parentCell) continue;
				kv.second.destroyPending = false;
				s_destroyPending--;
				hullRefIDs[count++] = kv.first;
				if (count == capacity) {
					s_destroyPoll = s_destroyPending != 0;
					break;
				}
			}
			return count;
		}

		float Repair(UInt32 hullRefID)
		{
			if (CarCrush::IsClaiming(hullRefID)) return 0;
			auto it = s_hulls.find(hullRefID);
			if (it == s_hulls.end() || it->second.crushed) return 0;
			if (it->second.destroyPending) {
				it->second.destroyPending = false;
				if (s_destroyPending) s_destroyPending--;
				if (!s_destroyPending) s_destroyPoll = false;
			}
			float maximum = ProfileHealth(it->second.profileForm);
			if (it->second.hp < 0) it->second.hp = maximum;
			float missing = maximum - it->second.hp;
			if (missing < 0) missing = 0;
			it->second.hp = maximum;
			return missing;
		}

		void ForgetHull(UInt32 hullRefID)
		{
			++s_bumpGeneration;
			APCRearRamp::Forget(hullRefID);
			MotorcycleParking::Forget(hullRefID);
			BumperContacts::Forget(hullRefID);
			RestingVehicle::Forget(hullRefID);
			auto found = s_hulls.find(hullRefID);
			if (found != s_hulls.end() && found->second.destroyPending && s_destroyPending)
				s_destroyPending--;
			if (!s_destroyPending) s_destroyPoll = false;
			s_hulls.erase(hullRefID);
			s_pendingCfg.erase(hullRefID);
			if (s_bumped.erase(hullRefID))
				HkDetachBumpedHullFilter(hullRefID, nullptr);
			s_datumSyncAudits.erase(hullRefID);
			if (s_pendingActivation == hullRefID) s_pendingActivation = 0;
			for (auto it = s_migratedHull.begin(); it != s_migratedHull.end();) {
				if (it->second == hullRefID) it = s_migratedHull.erase(it);
				else ++it;
			}
		}

		//a parked hull is placed through its ref and render node, the keyframed body follows the node
		bool Pose(TESObjectREFR* hull, const NiVector3& position, const float (&quaternion)[4])
		{
			if (!hull || !IsHull(hull->refID)) return false;
			const UInt32 id = hull->refID, world = SpawnedActorWorld();
			const TESForm* base = hull->baseForm;
			auto current = [&]() {
				return SpawnedActorWorld() == world && LookupForm(id) == hull && hull->baseForm == base && !hull->IsDeleted();
			};
			UInt8* worldObj = nullptr;
			NiAVObject* root = nullptr;
			UInt8* body = HkResolveBody(hull, &worldObj, &root);
			if (!body || !worldObj || !root) return false;
			auto sameBody = [&]() {
				if (!current()) return false;
				UInt8* freshWorld = nullptr;
				NiAVObject* freshRoot = nullptr;
				UInt8* freshBody = HkResolveBody(hull, &freshWorld, &freshRoot);
				return freshBody == body && freshWorld == worldObj && freshRoot == root;
			};
			float m[9];
			HavokBody::MatrixFromRotation({quaternion[0], quaternion[1], quaternion[2], quaternion[3]}, m);
			for (int i = 0; i < 9; i++)
				if (!std::isfinite(m[i])) return false;
			//the node holds the body rotation row by row, the game's clockwise yaw reads out of it as the inverse angle
			NiMatrix33 rotation;
			for (int r = 0; r < 3; r++)
				for (int c = 0; c < 3; c++) rotation.cr[r][c] = m[r * 3 + c];
			hull->position = position;
			hull->rotation = SceneWorldAngles(rotation);
			//the mount reads its attitude from the render node, so the node turns with the ref and the body
			NiVector3 at = position;
			ThisCall<UInt32>(kAddr_SetLocationOnReference, hull, &at);
			SetAngleZ(hull, hull->rotation.x, hull->rotation.y, hull->rotation.z);
			if (!sameBody()) return false;
			root->m_transformLocal.rotate = rotation;
			root->LocalTranslate() = at;
			if (root->m_parent) {
				float scale = root->m_parent->m_transformWorld.scale;
				if (!std::isfinite(scale) || scale <= 0.001f) return false;
				NiTransform inverseParent;
				root->m_parent->m_transformWorld.GetInverse(inverseParent);
				root->m_transformLocal.rotate = inverseParent.rotate;
				root->m_transformLocal.rotate *= rotation;
				root->LocalTranslate().SetPS((inverseParent.rotate * at.PS())
					* _mm_set_ps1(inverseParent.scale) + inverseParent.translate.PS());
			}
			hkVector4 pos(position.x / kGameUnitsPerHavok,
				position.y / kGameUnitsPerHavok, position.z / kGameUnitsPerHavok, 0);
			hkQuaternion rot(quaternion[0], quaternion[1], quaternion[2], quaternion[3]);
			((bhkRigidBody*)worldObj)->SetPositionAndRotation(&pos, &rot);
			if (!sameBody()) return false;
			hkVector4 zero(0, 0, 0, 0);
			((hkpRigidBody*)body)->motion.SetLinearVelocity(&zero);
			if (!sameBody()) return false;
			((hkpRigidBody*)body)->motion.SetAngularVelocity(&zero);
			if (!sameBody()) return false;
			UpdateSceneObject((UInt8*)root);
			Log("onebody: pose %08X ref %.3f/%.3f/%.3f up %.3f at %.1f", hull->refID, hull->rotation.x,
				hull->rotation.y, hull->rotation.z, root->m_transformWorld.rotate.cr[2][2], position.z);
			return true;
		}

		bool Relocate(TESObjectREFR* hull, const NiVector3& position, float heading)
		{
			if (hull && APCRearRamp::BlocksMovement(hull->refID)) return false;
			if (!hull || !IsHull(hull->refID)) return false;
			const UInt32 id = hull->refID, world = SpawnedActorWorld();
			const TESForm* base = hull->baseForm;
			auto current = [&]() {
				return SpawnedActorWorld() == world && LookupForm(id) == hull && hull->baseForm == base && !hull->IsDeleted();
			};
			MotorcycleParking::Forget(hull->refID);
			MotorcycleParking::Present(hull);
			if (!current()) return false;
			float wdx = position.x - hull->position.x;
			float wdy = position.y - hull->position.y;
			float wdz = position.z - hull->position.z;
			if (wdx * wdx + wdy * wdy + wdz * wdz > 500.0f * 500.0f)
				Log("warp: Relocate %08X %.0f/%.0f/%.0f -> %.0f/%.0f/%.0f caller %p",
					hull->refID, hull->position.x, hull->position.y,
					hull->position.z, position.x, position.y, position.z,
					_ReturnAddress());
			//the game yaw runs clockwise, the body turns the other way by the same angle
			float bodyYaw = heading - 1.57079633f;
			float quaternion[4] = {0, 0, sinf(-bodyYaw * 0.5f), cosf(-bodyYaw * 0.5f)};
			return Pose(hull, position, quaternion);
		}

		bool Relocate(TESObjectREFR* hull, const NiVector3& position, float heading, float pitch, float roll)
		{
			if (pitch == 0 && roll == 0) return Relocate(hull, position, heading);
			if (hull && APCRearRamp::BlocksMovement(hull->refID)) return false;
			if (!hull || !IsHull(hull->refID)) return false;
			float columns[3][4];
			if (!RecoveryPlacement::GroundRotation(heading, pitch, roll, columns))
				return Relocate(hull, position, heading);
			const UInt32 id = hull->refID, world = SpawnedActorWorld();
			const TESForm* base = hull->baseForm;
			MotorcycleParking::Forget(hull->refID);
			MotorcycleParking::Present(hull);
			if (SpawnedActorWorld() != world || LookupForm(id) != hull || hull->baseForm != base || hull->IsDeleted())
				return false;
			float matrix[9];
			for (unsigned r = 0; r < 3; ++r)
				for (unsigned c = 0; c < 3; ++c) matrix[r * 3 + c] = columns[c][r];
			HavokBody::Rotation q = HavokBody::RotationFromMatrix(matrix);
			float quaternion[4] = {q.x, q.y, q.z, q.w};
			Log("onebody: hull %08X seated heading %.2f pitch %.3f roll %.3f at %.0f/%.0f/%.1f", id, heading,
				pitch, roll, position.x, position.y, position.z);
			return Pose(hull, position, quaternion);
		}

		bool LevelGroundNear(TESObjectREFR* hull, const NiVector3& centre, unsigned& cursor, NiVector3& site)
		{
			NiAVObject* root = hull ? hull->GetRefNiNode() : nullptr;
			if (!root) return false;
			LandingFootprint::Pose pose;
			pose.scale = root->m_transformWorld.scale;
			while (cursor < LandingFootprint::kSearchSites) {
				auto offset = LandingFootprint::SearchOffset(cursor++);
				pose.position = {centre.x + offset.x, centre.y + offset.y, centre.z};
				if (!LandingFootprint::Valid(pose)) return false;
				//the heightmap screens a site without a cast, the pick budget goes on the one that passes
				LandingFootprint::Sample samples[LandingFootprint::kWheelCount];
				bool land = true;
				for (unsigned i = 0; i < LandingFootprint::kWheelCount && land; ++i) {
					auto wheel = LandingFootprint::WheelOffset(pose, i);
					land = LandHeight(hull, pose.position.x + wheel.x, pose.position.y + wheel.y, &samples[i].groundZ);
					samples[i].valid = samples[i].support = true;
				}
				if (!land) continue;
				auto landing = LandingFootprint::Evaluate(pose, samples);
				if (landing.status != LandingFootprint::kSafe) continue;
				site = NiVector3(pose.position.x, pose.position.y, landing.restOriginZ);
				return true;
			}
			return false;
		}

		bool RecoverParkedAircraft(TESObjectREFR* hull, const NiVector3& site, bool commit)
		{
			if (!hull || !ReadyForDrive(hull->refID) || IsBumped(hull->refID)
				|| VehicleBusy(hull->refID)) return false;
			GearStatus gear;
			//a gear with no pose yet deploys on the ground it is stood on
			if (!ReadGearStatus(hull->refID, gear) || gear.moving || (gear.posed && !gear.down)) return false;
			NiAVObject* root = hull->GetRefNiNode();
			if (!root) return false;
			LandingFootprint::Pose pose;
			pose.position = { site.x, site.y, site.z };
			pose.scale = root->m_transformWorld.scale;
			if (!LandingFootprint::Valid(pose)) return false;
			LandingFootprint::Sample samples[LandingFootprint::kWheelCount];
			for (unsigned i = 0; i < LandingFootprint::kWheelCount; ++i) {
				auto offset = LandingFootprint::WheelOffset(pose, i);
				DatumRayTrace trace;
				if (!RayGroundZ(site.x + offset.x, site.y + offset.y, site.z,
					hull, &samples[i].groundZ, 128, nullptr, &trace, true)) return false;
				samples[i].valid = samples[i].support = true;
				samples[i].normal = { trace.normal.x, trace.normal.y, trace.normal.z };
			}
			auto landing = LandingFootprint::Evaluate(pose, samples);
			if (landing.status != LandingFootprint::kSafe) return false;
			NiVector3 at(site.x, site.y, landing.restOriginZ);
			hkMatrix3x4 rotation;
			memset(&rotation, 0, sizeof(rotation));
			rotation.cr[0][0] = rotation.cr[1][1] = rotation.cr[2][2] = 1;
			FlightQuery::Params params;
			params.strictRecovery = params.parkedRighting = true;
			params.rotation = &rotation;
			params.excludeRefID[0] = hull->refID;
			FlightShell::CastRequest request;
			request.kind = FlightShell::kCastOverlapVerify;
			request.useLiveOrientation = false;
			request.startPos = request.endPos = { at.x, at.y, at.z };
			FlightShell::CastResult result;
			if (!FlightQuery::Execute(hull, request, result, params) || !result.valid
				|| result.startOverlap || result.hasObstruction || result.trafficVeto
				|| (result.rejectMask & (FlightShell::kReject_NonFinite | FlightShell::kReject_OutOfRange)))
				return false;
			if (!commit) return true;
			if (!Relocate(hull, at, 1.57079633f)) return false;
			ResetBaseRest(hull);
			s_datumSyncAudits.erase(hull->refID);
			auto& state = s_hulls.at(hull->refID);
			state.datumPending = false;
			state.gear.datumQueued = true;
			Log("distribution: recovered aircraft %08X to %.2f/%.2f/%.2f",
				hull->refID, at.x, at.y, at.z);
			return true;
		}

		MountRightResult RightForMount(TESObjectREFR* hull)
		{
			if (hull && APCRearRamp::BlocksMovement(hull->refID)) return kMountRightFailed;
			if (!hull || !IsHull(hull->refID)) return kMountRightFailed;
			UInt8* worldObj = nullptr;
			NiAVObject* root = nullptr;
			UInt8* body = HkResolveBody(hull, &worldObj, &root);
			if (!body || !worldObj || !root) return kMountRightFailed;
			hkQuaternion bodyRotation;
			((bhkRigidBody*)worldObj)->GetRotation(&bodyRotation);
			HavokBody::Rotation rotation = {
				bodyRotation.x, bodyRotation.y, bodyRotation.z, bodyRotation.w
			};
			float matrix[9];
			HavokBody::MatrixFromRotation(rotation, matrix);
			HavokBody::Frame frame = HavokBody::FrameFromMatrix(matrix);
			if (!HavokBody::MountRightingNeeded(frame.upDot))
				return kMountRightUnchanged;
			float fallbackHeading = hull->rotation.z + 1.57079633f;
			while (fallbackHeading < 0) fallbackHeading += 6.2831853f;
			while (fallbackHeading >= 6.2831853f) fallbackHeading -= 6.2831853f;
			float heading = HavokBody::MountHeadingFromMatrix(matrix, fallbackHeading);
			//the ref is a mirror and can drift from where the body actually lies,
			//righting must happen at the body's own spot or the hull visibly jumps
			NiVector3 position = root->m_transformWorld.translate;
			Log("onebody: mount right ref %.1f/%.1f/%.1f root %.1f/%.1f/%.1f",
				hull->position.x, hull->position.y, hull->position.z,
				position.x, position.y, position.z);
			//a toppled hull's origin lies near the ground, righting it in place
			//buries the wheel and the anti-clip response punts it airborne, so the
			//probe must find real terrain and seat the upright pose at rest height
			float groundZ = 0;
			if (RayGroundZ(position.x, position.y, position.z, hull, &groundZ)) {
				float restZ = groundZ + kRestClearance;
				//one ray beside a ledge reads the lower terrace, a reseat only
				//corrects small errors, a large move buries or launches the hull
				if (restZ > position.z - 12.0f && restZ < position.z + kMaxDatumLift)
					position.z = restZ;
				else Log("onebody: mount right reseat refused, ground %.1f vs z %.1f",
					groundZ, position.z);
			}
			else Log("onebody: mount right ground miss at %.1f/%.1f/%.1f",
				position.x, position.y, position.z);
			float priorZ = hull->position.z;
			if (!Relocate(hull, position, heading)) return kMountRightFailed;
			Log("onebody: mount righted %08X up %.2f z %.1f -> %.1f",
				hull->refID, frame.upDot, priorZ, position.z);
			return kMountRightApplied;
		}

		static bool AdoptHull(TESObjectREFR* hull)
		{
			if (!hull || !hull->baseForm || hull->IsActor()
				|| hull->IsDeleted() || hull->GetDisabled()) return false;
			UInt32 profileForm = ProfileFormForRef(hull);
			if (!profileForm) return false;
			HullState st;
			st.profileForm = profileForm;
			st.hp = ProfileHealth(profileForm);
			if (Config* profile = ProfileForForm(profileForm))
				st.groundOnConfigure = RestingVehicle::Eligible(*profile);
			st.stanceOnConfigure = !st.groundOnConfigure;
			s_hulls[hull->refID] = st;
			s_pendingCfg.insert(hull->refID);
			Log("onebody: direct hull %08X adopted at %.0f/%.0f/%.0f", hull->refID,
				hull->position.x, hull->position.y, hull->position.z);
			return true;
		}

		bool EnsureHull(TESObjectREFR* hull)
		{
			if (!hull) return false;
			auto found = s_hulls.find(hull->refID);
			if (found != s_hulls.end()) {
				//a deleted hull's record outlives it, a recycled ref id belongs to whichever base it holds now
				UInt32 current = hull->baseForm ? ProfileFormForHullBase(hull->baseForm->refID) : 0;
				if (!current || current == found->second.profileForm) return true;
				Log("onebody: hull %08X record for %08X dropped, the ref now holds a %08X base",
					hull->refID, found->second.profileForm, current);
				ForgetHull(hull->refID);
			}
			return AdoptHull(hull);
		}

		//dev diagnostic: the jump dump compares the yank
		//destination against every hull's parked spot
		void LogHullPositions()
		{
			UInt32 shown = 0;
			for (auto& kv : s_hulls) {
				TESForm* form = LookupForm(kv.first);
				if (!form || form->typeID != kFormType_TESObjectREFR) continue;
				TESObjectREFR* hull = (TESObjectREFR*)form;
				Log("onebody: hull %08X at %.0f/%.0f/%.0f cell %p",
					kv.first, hull->position.x, hull->position.y,
					hull->position.z, hull->parentCell);
				if (++shown == 12) break;
			}
		}

		static bool ConfiguredBody(UInt32 hullRefID)
		{
			auto found = s_hulls.find(hullRefID);
			return found != s_hulls.end() && found->second.configuredBody
				&& !found->second.crushed && s_pendingCfg.count(hullRefID) == 0;
		}

		bool ReadyForDrive(UInt32 hullRefID)
		{
			return !APCRearRamp::BlocksMovement(hullRefID) && !CarCrush::IsClaiming(hullRefID)
				&& ConfiguredBody(hullRefID);
		}

		const char* Unready(UInt32 hullRefID)
		{
			if (APCRearRamp::BlocksMovement(hullRefID)) return "its rear ramp is moving";
			if (CarCrush::IsClaiming(hullRefID)) return "a crush has claimed it";
			auto found = s_hulls.find(hullRefID);
			if (found == s_hulls.end()) return "it has no hull record";
			if (found->second.crushed) return "it is crushed";
			if (s_pendingCfg.count(hullRefID)) return "its body is still to be configured";
			return found->second.configuredBody ? "nothing" : "its body was never configured";
		}

		bool ReadyForParkedAction(UInt32 hullRefID)
		{
			return hullRefID != s_resumeHullID && !CarCrush::IsClaiming(hullRefID)
				&& ConfiguredBody(hullRefID);
		}

		bool IsBumped(UInt32 refID)
		{
			return s_bumped.count(refID) != 0;
		}

		void ResetBaseRest(TESObjectREFR* hull)
		{
			UInt8* root = GetVehicleNode(hull);
			NiAVObject* base = root ? (NiAVObject*)((UInt8*(__cdecl*)(UInt8*,
				const char*))kAddr_GetObjectByName)(root, "Base") : nullptr;
			if (!base) return;
			bool moved = fabsf(base->m_transformLocal.translate.x) > 0.05f
				|| fabsf(base->m_transformLocal.translate.y) > 0.05f
				|| fabsf(base->m_transformLocal.translate.z) > 0.05f;
			if (!moved) return;
			Log("onebody: base rest reset for %08X, was %.1f/%.1f/%.1f",
				hull ? hull->refID : 0,
				base->m_transformLocal.translate.x,
				base->m_transformLocal.translate.y,
				base->m_transformLocal.translate.z);
			//base rotation carries the motorcycle rig's authored quarter-turn
			base->m_transformLocal.translate = { 0, 0, 0 };
			UpdateSceneObject((UInt8*)base);
		}

		static bool ConfigureParked(TESObjectREFR* hull, bool ground, bool released)
		{
			if (!hull || !hull->parentCell || !hull->parentCell->IsAttached()) return false;
			if (CarCrush::IsClaiming(hull->refID)) return false;
			if (Health(hull->refID) == 0) return true;
			if (ground && hull->refID == s_resumeHullID) ground = false;
			//a bumped hull is live physics, the reconciler and claims must not
			//re-park it mid flight, the settle watcher owns its return
			if (s_bumped.count(hull->refID)) return false;
			ResetBaseRest(hull);
			UInt8* worldObj = nullptr;
			NiAVObject* root = nullptr;
			UInt8* body = HkResolveBody(hull, &worldObj, &root);
			if (!body || !worldObj || !root) return false;
			if (!((hkpWorldObject*)body)->pWorld) return false;
			bhkNiCollisionObject* collision = root->m_collisionObject;
			if (!collision) return false;
			hkpRigidBody* rigid = (hkpRigidBody*)body;
			if (rigid->motion.bodyMassInv <= 0) {
				collision->SetMotionType(hkpMotion::kMotionType_Dynamic,
					(bhkRigidBody*)worldObj, true);
				if (rigid->motion.bodyMassInv <= 0) return false;
			}
			rigid->friction = OneBodyPolicy::kParkedFriction;
			rigid->layerType = LAYER_CAMERAPICK;
			rigid->filterFlags &= ~(hkpWorldObject::kFilterFlag_Linked
				| hkpWorldObject::kFilterFlag_NoCollision);
			rigid->group = 0;
			ThisCall<void>(kFunc_UpdateCFilter, worldObj);
			//only the cell's dynamic bucket is updated per frame, a container ref is
			//placed static and its moving body flickers against stale culling
			if (hull->parentCell && root->m_parent) {
				NiNode* dyn = ThisCall<NiNode*>(0x5497A0, hull->parentCell);	//GetChildNode(cell, 4)
				if (dyn && root->m_parent != dyn) dyn->AddObject(root, true);
			}
			hkVector4 zero(0, 0, 0, 0);
			rigid->motion.SetLinearVelocity(&zero);
			rigid->motion.SetAngularVelocity(&zero);
			collision->SetMotionType(hkpMotion::kMotionType_KeyframedRigid,
				(bhkRigidBody*)worldObj, true);
			if (rigid->motion.type != hkpMotion::kMotionType_KeyframedRigid)
				return false;
			if (ground) {
				OneBodyPolicy::ParkedDatumResult datum = ApplyParkedDatum(
					hull, worldObj, body, root, true);
				auto pending = s_hulls.find(hull->refID);
				OneBodyPolicy::DatumRetryState retry;
				if (pending != s_hulls.end())
					retry = RecordDatumResult(pending->second, datum);
				if (retry.pending && datum != OneBodyPolicy::kParkedDatumUnchanged)
					Log("onebody: hull %08X parked datum %s from %.1f, retry %u in %.1fs while unloaded or unsafe",
						hull->refID,
						datum == OneBodyPolicy::kParkedDatumUnsupported ? "unsupported"
							: datum == OneBodyPolicy::kParkedDatumUnsafe ? "unsafe" : "missed",
						hull->position.z, retry.failures, retry.wait);
			}
			UInt8* configuredBody = body;
			body = HkResolveBody(hull, &worldObj, &root);
			collision = root ? root->m_collisionObject : nullptr;
			rigid = body ? (hkpRigidBody*)body : nullptr;
			if (!body || !worldObj || !root || !collision || body != configuredBody)
				return false;
			if (rigid->motion.type != hkpMotion::kMotionType_KeyframedRigid)
				return false;
			//old saves can carry the removed custom prompt redirect
			hull->extraDataList.RemoveByType(kXData_ExtraActivateRef);
			auto state = s_hulls.find(hull->refID);
			if (state != s_hulls.end()) state->second.configuredBody = body;
			BumperContacts::Bind(hull);
			MotorcycleParking::Present(hull);
			if (released) {
				RestingVehicle::CaptureParked(hull);
				if (state != s_hulls.end()) {
					state->second.datumPending = false;
					state->second.datumFailures = 0;
					state->second.datumRetryWait = 0;
					state->second.groundOnConfigure = false;
				}
			}
			Log("onebody: hull %08X %s, motion %u layer %u flags %08X baseType %u rot %.3f/%.3f up %.3f",
				hull->refID, released ? "released parked" : "parked native",
				rigid->motion.type, rigid->layerType & 0x7F, hull->flags,
				hull->baseForm ? hull->baseForm->typeID : 0, hull->rotation.x, hull->rotation.y,
				root->m_transformWorld.rotate.cr[2][2]);
			return true;
		}

		TESObjectREFR* Convert(Actor* veh)
		{
			if (!veh) return nullptr;
			if (UInt32 hullID = HullFor(veh->refID)) {
				TESForm* form = LookupForm(hullID);
				return form && form->typeID == kFormType_TESObjectREFR
					? (TESObjectREFR*)form : nullptr;
			}
			if (!veh->parentCell || !veh->baseForm) return nullptr;
			if (veh->flags & 0x20) return nullptr;	//deleted
			if (s_doomed.count(veh->refID)) return nullptr;	//retired, deletion pending
			if (s_condemned.count(veh->refID)) return nullptr;	//the sweep owns it
			Config* p = ProfileForForm(veh->baseForm->refID);
			if (!p || !p->proxyLow) return nullptr;
			TESForm* proxy = LookupForm(SiblingFormID(veh, p->proxyLow));
			if (!proxy) return nullptr;
			TESObjectREFR* hull = ((TESObjectREFR*(__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float))
				kAddr_PlaceAtMe)(veh, proxy, 1, 0, 0, 0);
			if (!hull) return nullptr;
			//hull frame is x forward, the actor convention is y forward
			hull->rotation.z = veh->rotation.z - 1.57079633f;
			HullState st;
			st.profileForm = veh->baseForm->refID;
			st.hp = veh->avOwner.GetActorValue(16);
			st.groundOnConfigure = true;
			s_hulls[hull->refID] = st;
			s_pendingCfg.insert(hull->refID);
			s_migratedHull[veh->refID] = hull->refID;
			Log("onebody: seed %08X converted to hull %08X", veh->refID, hull->refID);
			RetireCreature(veh);
			return hull;
		}

		bool BeginMount(TESObjectREFR* hull, TESObjectREFR* activator,
			UInt8 arg3, TESForm* arg4, UInt32 arg5)
		{
			if (!hull || activator != PlayerCharacter::GetSingleton()) return false;
			if (CarCrush::IsClaiming(hull->refID)) return true;
			auto found = s_hulls.find(hull->refID);
			if (found == s_hulls.end()) {
				if (!EnsureHull(hull)) return false;
				found = s_hulls.find(hull->refID);
			}
			if (found->second.hp >= 0 && found->second.hp < 1.0f) {
				Log("onebody: hull %08X is a wreck, mount refused", hull->refID);
				return true;
			}
			//a trailer is never driven, the native container activation opens its bed
			if (Config* profile = ProfileForForm(found->second.profileForm)) {
				if (profile->trailer) {
					Log("onebody: hull %08X is a trailer, activation opens storage", hull->refID);
					return false;
				}
			}
			if (OneBodyPolicy::DeferActivation(s_pendingCfg.count(hull->refID) != 0,
				IsUnoccupiedCoasting(hull->refID))) {
				s_pendingActivation = hull->refID;
				Log("onebody: hull %08X activation queued until body is ready", hull->refID);
				return true;
			}
			RouteHullActivation(hull, activator, arg3, arg4, arg5);
			return true;
		}

		//a moving vehicle wakes a parked hull into real physics before contact, the
		//solver then resolves the hit with authored masses, and the settle watcher
		//keyframes it again at whatever transform it comes to rest on. untouched
		//hulls are never promoted and never move
		static bool Promote(UInt32 hullRefID, float speed, bool policyGate)
		{
			if (s_promoting) return false;
			s_promoting = true;
			struct Guard { ~Guard() { s_promoting = false; } } guard;
			const unsigned generation = s_bumpGeneration;
			if (APCRearRamp::BlocksMovement(hullRefID)) return false;
			if (CarCrush::IsClaiming(hullRefID)) return true;
			if (Health(hullRefID)==0) return false;
			if ((policyGate && !s_cfgGlobal.parkedBump) || !IsHull(hullRefID)
				|| AnySessionDriving(hullRefID) || IsUnoccupiedCoasting(hullRefID)) return false;
			auto live = s_bumped.find(hullRefID);
			if (live != s_bumped.end()) {
				live->second.rest = 0;
				return true;
			}
			TESForm* form = LookupForm(hullRefID);
			if (!form || form->typeID != kFormType_TESObjectREFR) return false;
			TESObjectREFR* hull = (TESObjectREFR*)form;
			if (!hull->parentCell || !hull->parentCell->IsAttached() || hull->IsDeleted() || hull->GetDisabled()) return false;
			Config* bumpProfile = ProfileForForm(DatumProfileForm(hull));
			//unoccupied boats are moored; the road bump watcher has no buoyancy solver
			if (bumpProfile && (bumpProfile->boat || bumpProfile->fixedWing)) return false;
			//match the four bumped-hull contact-filter slots; leave excess road hulls parked
			if (bumpProfile && RestingVehicle::Eligible(*bumpProfile)
				&& s_bumped.size() >= kBumpedHullFilterSlots) return false;
			UInt8* worldObj = nullptr;
			NiAVObject* root = nullptr;
			UInt8* body = HkResolveBody(hull, &worldObj, &root);
			if (!body || !worldObj || !((hkpWorldObject*)body)->pWorld
				|| ((hkpWorldObject*)body)->pWorld->criticalOperationsLockCount || !root
				|| !root->m_collisionObject) return false;
			hkpRigidBody* rigid = (hkpRigidBody*)body;
			const auto shape = rigid->cdBody.shape;
			auto current = [&]() {
				if (generation != s_bumpGeneration || !IsHull(hullRefID)) return false;
				TESObjectREFR* fresh = nullptr; NiAVObject* freshRoot = nullptr; UInt8* freshWrapper = nullptr;
				auto freshBody = (hkpRigidBody*)HkResolveBodyByID(hullRefID, &freshWrapper, &freshRoot, &fresh);
				return fresh == hull && freshBody == rigid && freshRoot == root && freshWrapper == worldObj
					&& fresh && fresh->parentCell && fresh->parentCell->IsAttached()
					&& !fresh->IsDeleted() && !fresh->GetDisabled() && freshBody
					&& freshBody->pWorld && !freshBody->pWorld->criticalOperationsLockCount
					&& freshBody->cdBody.shape == shape;
			};
			root->m_collisionObject->SetMotionType(hkpMotion::kMotionType_Dynamic,
				(bhkRigidBody*)worldObj, true);
			if (!current() || !(rigid->motion.bodyMassInv > 0)) return false;
			rigid->UpdateMotion();
			if (!current()) return false;
			MotorcycleParking::Forget(hullRefID);
			MotorcycleParking::Present(hull);
			if (!current()) return false;
			s_bumped[hullRefID] = BumpedSettle();
			HkAttachBumpedHullFilter(body, hullRefID);
			if (!current()) return false;
			Log("onebody: hull %08X bumped at %.0f, mass %.0f",
				hullRefID, speed, 1.0f / rigid->motion.bodyMassInv);
			return true;
		}

		bool Bump(UInt32 hullRefID, float speed) { return Promote(hullRefID, speed, true); }
		bool WakeHull(UInt32 hullRefID, float speed) { return Promote(hullRefID, speed, false); }

		//a hull with resting tyre support drops and settles on it, a two wheeler takes its stand stance
		static bool SettleNow(UInt32 hullRefID)
		{
			TESForm* form = LookupForm(hullRefID);
			TESObjectREFR* hull = form && form->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)form
				: nullptr;
			if (!hull || !hull->parentCell || !hull->parentCell->IsAttached()) return false;
			Config* profile = ProfileForForm(DatumProfileForm(hull));
			bool supported = profile && RestingVehicle::Eligible(*profile);
			bool done = supported ? WakeHull(hullRefID, 0) : MotorcycleParking::Seat(hull);
			Log("onebody: hull %08X delivery settle %s%s", hullRefID, supported ? "wake" : "stance",
				done ? "" : " refused");
			return done;
		}

		//the hull sits on its parked datum once the datum has been read or the profile has none
		static bool DatumSettled(const HullState& state)
		{
			return !state.datumPending
				|| state.datumResult == OneBodyPolicy::kParkedDatumAccepted
				|| state.datumResult == OneBodyPolicy::kParkedDatumUnchanged
				|| state.datumResult == OneBodyPolicy::kParkedDatumUnsupported;
		}

		bool SettleWhenConfigured(UInt32 hullRefID)
		{
			auto state = s_hulls.find(hullRefID);
			if (state == s_hulls.end()) return false;
			if (!s_pendingCfg.count(hullRefID) && DatumSettled(state->second))
				return SettleNow(hullRefID);
			//the datum reads the ground first so the settle starts from a seated hull
			state->second.settlePending = true;
			RequestParkedDatum(hullRefID);
			return true;
		}

		struct RideEnd {
			UInt32 hull = 0;
			float linear[3] = {}, angular[3] = {};
			float wait = 0;
			float retry = 0;
			unsigned tries = 0;
		};
		constexpr unsigned kRideEnds = 8;
		constexpr float kRideEndWait = 2.0f; //seconds a left hull waits for its session to let go
		constexpr float kRideEndStill = .5f; //m/s below which it takes its parked stance instead
		constexpr float kStanceRetry = 1.0f; //seconds a standing hull waits before it asks for its stance again
		constexpr unsigned kStanceTries = 10;
		static RideEnd s_rideEnds[kRideEnds];

		static void ResetRideEnds()
		{
			for (RideEnd& e : s_rideEnds) e = {};
		}

		void SettleAfterRide(UInt32 hullRefID, const float (&linear)[3], const float (&angular)[3])
		{
			if (!hullRefID) return;
			TESForm* form = LookupForm(hullRefID);
			TESObjectREFR* hull = form && form->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)form
				: nullptr;
			if (!hull || !hull->parentCell || !hull->parentCell->IsAttached()) return;
			RideEnd* slot = nullptr;
			for (RideEnd& e : s_rideEnds)
				if (e.hull == hullRefID || (!slot && !e.hull)) slot = &e;
			if (!slot) slot = &s_rideEnds[0];
			*slot = {};
			slot->hull = hullRefID;
			for (unsigned i = 0; i < 3; ++i) {
				slot->linear[i] = std::isfinite(linear[i]) ? linear[i] : 0;
				slot->angular[i] = std::isfinite(angular[i]) ? angular[i] : 0;
			}
		}

		static void UpdateRideEnds(float dt)
		{
			for (RideEnd& e : s_rideEnds) {
				if (!e.hull) continue;
				if (AnySessionDriving(e.hull) || s_pendingCfg.count(e.hull)) {
					if ((e.wait += dt) >= kRideEndWait) e = {};
					continue;
				}
				if (e.retry > 0 && (e.retry -= dt) > 0) continue;
				RideEnd end = e;
				e = {};
				float speed = std::sqrt(end.linear[0] * end.linear[0] + end.linear[1] * end.linear[1]
								  + end.linear[2] * end.linear[2])
					* kGameUnitsPerHavok / 70.0f;
				float turn = std::sqrt(end.angular[0] * end.angular[0] + end.angular[1] * end.angular[1]
					+ end.angular[2] * end.angular[2]);
				if (speed < kRideEndStill && SettleNow(end.hull)) continue;
				//a two wheeler standing on its tyres keeps its place and asks again, under physics it would rest on its hull with its tyres in the ground
				TESForm* standing = speed < kRideEndStill && turn <= MotorcycleStance::kStopTurn ? LookupForm(end.hull) : nullptr;
				if (standing && standing->typeID == kFormType_TESObjectREFR && MotorcycleParking::Standing((TESObjectREFR*)standing)) {
					if (end.tries < kStanceTries) {
						e = end;
						e.retry = kStanceRetry;
						++e.tries;
					}
					Log("onebody: hull %08X left standing keeps its place, stance try %u of %u", end.hull, end.tries + 1, kStanceTries + 1);
					continue;
				}
				if (!Promote(end.hull, speed, false)) {
					Log("onebody: hull %08X left by its ride at %.1f m/s stays parked, wake refused", end.hull, speed);
					continue;
				}
				UInt8* wrapper = nullptr;
				NiAVObject* root = nullptr;
				auto* body = (hkpRigidBody*)HkResolveBodyByID(end.hull, &wrapper, &root);
				if (body && body->IsMobile()) {
					hkVector4 linear(end.linear[0], end.linear[1], end.linear[2], 0);
					hkVector4 angular(end.angular[0], end.angular[1], end.angular[2], 0);
					body->motion.SetLinearVelocity(&linear);
					body->motion.SetAngularVelocity(&angular);
					body->UpdateMotion();
				}
				Log("onebody: hull %08X left by its ride at %.1f m/s goes on under physics", end.hull, speed);
			}
		}

		struct Apart {
			UInt32 hull = 0, rider = 0;
			UInt16 group = 0;
			float age = 0;
		};
		constexpr unsigned kAparts = 8;
		constexpr float kApartLimit = 5.0f; //seconds a ragdoll may stay overlapped before the hull collides with it again
		static Apart s_aparts[kAparts];

		static void ResetAparts()
		{
			for (Apart& a : s_aparts) a = {};
		}

		static hkpRigidBody* ApartBody(UInt32 hullRefID, UInt8*& worldObj)
		{
			NiAVObject* root = nullptr;
			worldObj = nullptr;
			auto* body = (hkpRigidBody*)HkResolveBodyByID(hullRefID, &worldObj, &root);
			return body && worldObj && body->pWorld && !body->pWorld->criticalOperationsLockCount ? body : nullptr;
		}

		void HoldApart(UInt32 hullRefID, Actor* rider)
		{
			UInt16 group = rider ? (UInt16)(VehicleFilterInfo(rider, LAYER_CAMERAPICK) >> 16) : 0;
			UInt32 riderRefID = rider ? rider->refID : 0;
			if (!hullRefID || !riderRefID || !group) return;
			UInt8* worldObj = nullptr;
			hkpRigidBody* body = ApartBody(hullRefID, worldObj);
			if (!body) return;
			Apart* slot = nullptr;
			for (Apart& a : s_aparts)
				if (a.hull == hullRefID || (!slot && !a.hull)) slot = &a;
			if (!slot) return;
			*slot = {hullRefID, riderRefID, group, 0};
			body->group = group;
			ThisCall<void>(kFunc_UpdateCFilter, worldObj);
		}

		static void UpdateAparts(float dt)
		{
			for (Apart& a : s_aparts) {
				if (!a.hull) continue;
				UInt8* worldObj = nullptr;
				hkpRigidBody* body = ApartBody(a.hull, worldObj);
				TESForm* form = LookupForm(a.rider);
				Actor* rider = form && form->IsActor() ? (Actor*)form : nullptr;
				bool gone = !rider || rider->IsDeleted() || !rider->GetRefNiNode();
				//a ride on the hull owns its group from the moment it starts
				if (AnySessionDriving(a.hull)) {
					Log("onebody: hull %08X ridden again after %.1fs, hold apart from %08X ends", a.hull, a.age, a.rider);
					a = {};
					continue;
				}
				bool parted = gone || !body || (a.age += dt) >= kApartLimit
					|| BicycleFall::Separated(rider, body, (bhkCharacterController*)GetCharCtrl(rider));
				if (!parted) continue;
				//a repark since may already have given the hull its own group back
				if (body && body->group == a.group) {
					body->group = 0;
					ThisCall<void>(kFunc_UpdateCFilter, worldObj);
				}
				Log("onebody: hull %08X collides with thrown rider %08X again after %.1fs%s", a.hull, a.rider, a.age,
					gone ? ", rider gone" : "");
				a = {};
			}
		}

		static void UpdateBumped(float dt)
		{
			bool paused = WorldClock::Held();
			static bool held = false;
			if (paused != held && !s_bumped.empty())
				Log("bump tyres: %s count %u", paused ? "pause" : "resume", (unsigned)s_bumped.size());
			held = paused;
			if (paused) {
				for (auto& entry : s_bumped) {
					auto& support = entry.second.support;
					support.valid = 0;
					for (auto& rate : support.rate) rate = 0;
				}
				return;
			}
			UInt32 rested[8];
			unsigned restedCount = 0;
			for (auto it = s_bumped.begin(); it != s_bumped.end();) {
				UInt32 hullID = it->first;
				if (CarCrush::IsClaiming(hullID)) { ++it; continue; }
				TESForm* form = LookupForm(hullID);
				TESObjectREFR* hull = form && form->typeID == kFormType_TESObjectREFR
					? (TESObjectREFR*)form : nullptr;
				UInt8* worldObj = nullptr;
				NiAVObject* root = nullptr;
				UInt8* body = hull && hull->parentCell
					? HkResolveBody(hull, &worldObj, &root) : nullptr;
				if (!body || Health(hullID)==0) {
					Log("onebody: bumped hull %08X unavailable or wrecked, dropped", hullID);
					it = s_bumped.erase(it);
					HkDetachBumpedHullFilter(hullID, body);
					continue;
				}
				const auto& motion = ((hkpRigidBody*)body)->motion;
				const auto& lv = motion.linVelocity;
				const auto& av = motion.angVelocity;
				float lin2 = lv.x * lv.x + lv.y * lv.y + lv.z * lv.z;
				float ang2 = av.x * av.x + av.y * av.y + av.z * av.z;
				BumpedSettle& settle = it->second;
				Config* profile = ProfileForForm(DatumProfileForm(hull));
				bool roadSupport = profile && RestingVehicle::Eligible(*profile);
				settle.age += dt;
				settle.rest = lin2 > 0.0025f || ang2 > 0.0025f ? 0 : settle.rest + dt;
				bool driving = AnySessionDriving(hullID);
				bool coasting = IsUnoccupiedCoasting(hullID);
				auto action = OneBodyPolicy::ResolveBumpedAction(driving, coasting,
					settle.rest, settle.age, lin2, ang2);
				if (action == OneBodyPolicy::kBumpedRelease) {
					Log("onebody: bumped hull %08X claimed by %s, cancelling settle at age %.2f rest %.2f motion %u",
						hullID, driving ? "ride" : "coast", settle.age, settle.rest,
						((hkpRigidBody*)body)->motion.type);
					it = s_bumped.erase(it);
					HkDetachBumpedHullFilter(hullID, body);
					continue;
				}
				HkAttachBumpedHullFilter(body, hullID);
				if (roadSupport) {
					RestingVehicle::SupportBumped(hull, *profile, settle.support, dt);
					settle.rest = settle.support.quiet;
					action = settle.rest >= ParkedTyre::kRestSeconds ? OneBodyPolicy::kBumpedPark : OneBodyPolicy::kBumpedWatch;
					if (settle.age >= settle.report) {
						settle.report = settle.age + 2;
						Log("bump tyres: %08X age %.2f speed %.3f angular %.3f support %X impulse %.1f brake %.1f rest %.2f",
							hullID, settle.age, settle.support.speed, settle.support.angularSpeed, settle.support.grounded,
							settle.support.normalImpulse, settle.support.brakeImpulse, settle.rest);
					}
				}
				if (action == OneBodyPolicy::kBumpedWatch) {
					++it;
					continue;
				}
				float settledAge = settle.age;
				bool supported = settle.support.applied;
				bool retained = profile && RestingVehicle::RetainBumpedPose(hull, *profile);
				//at rest: the ref fields learn the new spot so reload keeps it, the
				//node already tracks the body so nothing moves on screen
				hkVector4 hkPos;
				((bhkRigidBody*)worldObj)->GetPosition(&hkPos);
				NiVector3 pos = { hkPos.x * kGameUnitsPerHavok,
					hkPos.y * kGameUnitsPerHavok, hkPos.z * kGameUnitsPerHavok };
				if (retained) pos = hull->position;
				else ThisCall<UInt32>(kAddr_SetLocationOnReference, hull, &pos);
				float yaw = atan2f(root->m_transformWorld.rotate.cr[0][1],
					root->m_transformWorld.rotate.cr[1][1]);
				if (retained) yaw = hull->rotation.z;
				else ThisCall<UInt32>(kAddr_SetAngleOnReference, hull,
					hull->rotation.x, hull->rotation.y, yaw);
				it = s_bumped.erase(it);
				HkDetachBumpedHullFilter(hullID, body);
				//a live hull already settled against its supports; never solve a second height here
				bool parked = ConfigureParked(hull, false, true);
				if (!parked) {
					//a refused repark leaves the hull dynamic,
					//keep watching it and keep the biped filter on
					BumpedSettle retry;
					retry.age = settledAge;
					s_bumped[hullID] = retry;
					HkAttachBumpedHullFilter(body, hullID);
				}
				Log("onebody: bumped hull %08X settled at %.0f/%.0f/%.0f yaw %.2f,"
					" reparked %u suspension %u root-pose %u", hullID, pos.x, pos.y, pos.z, yaw,
					parked ? 1u : 0, supported ? 1u : 0, retained ? 1u : 0);
				if (parked && !roadSupport && restedCount < 8) rested[restedCount++] = hullID;
			}
			//a two wheeler come to rest takes its stand stance, left on its hull its tyres stand in the ground
			for (unsigned i = 0; i < restedCount; ++i) {
				TESForm* form = LookupForm(rested[i]);
				if (form && form->typeID == kFormType_TESObjectREFR && MotorcycleParking::Seat((TESObjectREFR*)form))
					Log("onebody: bumped hull %08X at rest took its stance", rested[i]);
			}
		}

		void Update(float dt)
		{
			UpdateBumped(dt);
			UpdateRideEnds(dt);
			UpdateAparts(dt);
			UpdateDatumSyncAudits();
			UInt32 generation = s_bumpGeneration;
			for (auto it = s_doomed.begin(); it != s_doomed.end();) {
				it->second -= dt;
				if (it->second > 0) { ++it; continue; }
				UInt32 id = it->first;
				s_doomed.erase(it);
				TESForm* f = LookupForm(id);
				VehicleReference actor(f && f->IsActor() ? static_cast<TESObjectREFR*>(f) : nullptr);
				ForgetVehicleRef(id);
				if (auto* ref = actor.Get(); ref && ref->GetDisabled()) DeleteTemporaryReference(ref);
				if (generation != s_bumpGeneration) return;
				it = s_doomed.upper_bound(id);
			}
			while (!s_condemned.empty()) {
				UInt32 id = *s_condemned.begin();
				s_condemned.erase(s_condemned.begin());
				TESForm* f = LookupForm(id);
				if (f && f->IsActor() && !static_cast<TESObjectREFR*>(f)->IsDeleted())
					RetireCreature(static_cast<Actor*>(f));
				if (generation != s_bumpGeneration) return;
			}
			s_bodyAuditTimer -= dt;
			if (s_bodyAuditTimer <= 0) {
				s_bodyAuditTimer = 0.25f;
				//one pending datum per tick, the whole set in one frame starves the
				//shared ray budget and every probe fails soft together
				UInt32 datumPick = 0;
				for (auto& kv : s_hulls) {
					if (!kv.second.datumPending) continue;
					//streamed-out bodies are rearmed by the existing body audit
					if (!kv.second.configuredBody) continue;
					//never touch a live hull, a mid-ride correction teleports the body
					//under the rider and books a phantom 500kJ crash
					if (OneBodyPolicy::MotionOwnsBody(AnySessionDriving(kv.first),
						IsUnoccupiedCoasting(kv.first), IsBumped(kv.first))
						|| kv.first == s_resumeHullID) continue;
					if (kv.second.datumRetryWait > 0) {
						kv.second.datumRetryWait -= 0.25f;
						if (kv.second.datumRetryWait > 0) continue;
						kv.second.datumRetryWait = 0;
					}
					if (!datumPick) datumPick = kv.first;
					if (kv.first > s_datumCursor) { datumPick = kv.first; break; }
				}
				if (datumPick) {
					s_datumCursor = datumPick;
					TESForm* df = LookupForm(datumPick);
					TESObjectREFR* dhull = df && df->typeID == kFormType_TESObjectREFR
						? (TESObjectREFR*)df : nullptr;
					UInt8* dworldObj = nullptr;
					NiAVObject* droot = nullptr;
					UInt8* dbody = dhull && dhull->parentCell
						? HkResolveBody(dhull, &dworldObj, &droot) : nullptr;
					bool resolved = dbody && dworldObj && droot;
					GroundQueryStats before = SceneQueries::Stats();
					UInt32 priorFailures = s_hulls[datumPick].datumFailures;
					OneBodyPolicy::ParkedDatumResult datum = resolved
						? ApplyParkedDatum(dhull, dworldObj, dbody, droot, true)
						: OneBodyPolicy::kParkedDatumUnloaded;
					OneBodyPolicy::DatumRetryState retry;
					auto retryHull = s_hulls.find(datumPick);
					if (retryHull != s_hulls.end())
						retry = RecordDatumResult(retryHull->second, datum);
					bool settle = retryHull != s_hulls.end() && retryHull->second.settlePending
						&& DatumSettled(retryHull->second);
					if (settle) retryHull->second.settlePending = false;
					UInt32 attempt = priorFailures < UINT_MAX
						? priorFailures + 1 : priorFailures;
					//stats snapshot before the control ray so the printed deltas
					//cover the datum probes alone
					GroundQueryStats datumStats = SceneQueries::Stats();
					float controlZ = 0;
					bool control = false;
					PlayerCharacter* cpc = PlayerCharacter::GetSingleton();
					if (retry.pending && datum != OneBodyPolicy::kParkedDatumUnchanged
						&& datum != OneBodyPolicy::kParkedDatumUnsupported
						&& datum != OneBodyPolicy::kParkedDatumUnloaded) {
						control = cpc && ProbeGround(cpc->position.x, cpc->position.y,
							cpc->position.z, WalkerProbeFilter(), &controlZ, nullptr, nullptr, nullptr);
#if DRIVABLES_BUILD_MODE == 0
						//developer builds only: which filter recipe sees the
						//heightfield here, one matrix names the working one
						if (cpc) {
							UInt32 candidates[4] = { 8, WalkerProbeFilter(),
								VehicleFilterInfo(dhull ? dhull : (TESObjectREFR*)cpc, 37), 37 };
							const char* names[4] = { "layer8", "walker", "vehicle", "bare37" };
							for (int c2 = 0; c2 < 4; c2++) {
								float gz = 0;
								bool pg = ProbeGround(cpc->position.x, cpc->position.y,
									cpc->position.z, candidates[c2], &gz, nullptr, nullptr, nullptr);
								float frac = 1.0f;
								bool pr = ProbeRay(cpc->position.x, cpc->position.y,
									cpc->position.z + 120.0f, cpc->position.x, cpc->position.y,
									cpc->position.z - 350.0f, candidates[c2], &frac);
								Log("probe matrix %s %08X: ground %d z %.1f | ray %d z %.1f (pc z %.1f)",
									names[c2], candidates[c2], pg ? 1 : 0, gz, pr ? 1 : 0,
									pr ? cpc->position.z + 120.0f - frac * 470.0f : 0,
									cpc->position.z);
							}
						}
#endif
					}
					const char* result = datum == OneBodyPolicy::kParkedDatumAccepted
						? "accepted" : datum == OneBodyPolicy::kParkedDatumUnsupported
							? "unsupported" : datum == OneBodyPolicy::kParkedDatumUnsafe ? "unsafe" : "miss";
					if (datum != OneBodyPolicy::kParkedDatumUnchanged
						&& datum != OneBodyPolicy::kParkedDatumUnloaded)
					Log("onebody: datum retry %08X attempt %u result %s next %.1fs cell %d resolved %d refZ %.1f rootZ %.1f control %d ctlZ %.1f rays %u hits %u acc %u self %u actor %u busy %u budget %u invalid %u",
						datumPick, attempt, result, retry.wait,
						dhull && dhull->parentCell ? 1 : 0, resolved ? 1 : 0,
						dhull ? dhull->position.z : 0,
						droot ? droot->m_transformWorld.translate.z : 0,
						control ? 1 : 0, controlZ,
						datumStats.rays - before.rays,
						datumStats.hits - before.hits,
						datumStats.accepted - before.accepted,
						datumStats.selfRejected - before.selfRejected,
						datumStats.actorRejected - before.actorRejected,
						datumStats.busy - before.busy,
						datumStats.budget - before.budget,
						datumStats.invalid - before.invalid);
					if (settle) SettleNow(datumPick);
				}
				if (s_destroyPending) s_destroyPoll = true;
				for (auto& kv : s_hulls) {
					if (kv.second.crushed || CarCrush::IsClaiming(kv.first)) continue;
					bool driving = AnySessionDriving(kv.first);
					bool coasting = IsUnoccupiedCoasting(kv.first);
					bool bumped = IsBumped(kv.first);
					OneBodyPolicy::BodyAuditResult audit = OneBodyPolicy::AuditBody(
						driving, coasting, bumped, false, false,
						kv.second.configuredBody, nullptr);
					Config* profile = ProfileForForm(kv.second.profileForm);
					bool rotorcraft = profile && IsVtolAircraft(*profile);
					if (audit == OneBodyPolicy::kBodyAuditIgnored && !rotorcraft) continue;
					TESForm* f = LookupForm(kv.first);
					TESObjectREFR* hull = f && f->typeID == kFormType_TESObjectREFR
						? (TESObjectREFR*)f : nullptr;
					UInt8* worldObj = nullptr;
					NiAVObject* root = nullptr;
					const bool attached = hull && hull->parentCell && hull->parentCell->IsAttached();
					UInt8* body = attached
						? HkResolveBody(hull, &worldObj, &root)
						: nullptr;
					if (profile && profile->fixedWing) {
						bool parked = !driving && !coasting && !bumped && kv.first != s_resumeHullID;
						if (parked) Plane::PresentParked(kv.first, root);
						//an aircraft that has not been flown this session carries no state at all,
						//and one sitting there is sitting on its gear
						const PlaneDynamics::State* flight = Plane::Get(kv.first);
						PlaneGearCollision::Want(kv.first, hull, *profile,
							parked && (!flight || flight->gear >= .999f));
					}
					if (rotorcraft) {
						UpdateGear(hull, root, body, kv.second,
							driving || coasting || bumped || kv.first == s_resumeHullID, 0.25f);
						const auto& gear = kv.second.gear;
						PlaneGearCollision::Want(kv.first, hull, *profile,
							root && body && !driving && !coasting && !bumped && kv.first != s_resumeHullID
							&& gear.available && gear.down && !gear.moving);
						if (!driving && !coasting && !bumped && kv.first != s_resumeHullID
							&& UsesRotorcraftPresentation(*profile))
							Rotorcraft::RestoreParkedNacelles(kv.first, root);
					}
					if (audit == OneBodyPolicy::kBodyAuditIgnored) continue;
					OneBodyPolicy::ParkedBodyContract contract;
					if (body) {
						hkpRigidBody* rigid = (hkpRigidBody*)body;
						contract.keyframed = rigid->motion.type
							== hkpMotion::kMotionType_KeyframedRigid;
						contract.activationLayer = (rigid->layerType & 0x7F)
							== LAYER_CAMERAPICK;
						contract.collisionEnabled = !(rigid->filterFlags
							& (hkpWorldObject::kFilterFlag_Linked
								| hkpWorldObject::kFilterFlag_NoCollision));
						contract.ungrouped = rigid->group == 0;
						contract.friction = rigid->friction;
					}
					audit = OneBodyPolicy::AuditBody(
						false, false, false, attached,
						body && ((hkpWorldObject*)body)->pWorld,
						kv.second.configuredBody, body, contract);
					if (audit == OneBodyPolicy::kBodyAuditKeep) continue;
					BumperContacts::Forget(kv.first);
					if (audit == OneBodyPolicy::kBodyAuditClear) {
						kv.second.configuredBody = nullptr;
						continue;
					}
					kv.second.configuredBody = nullptr;
					if (Config* restProfile = ProfileForForm(kv.second.profileForm))
						if (RestingVehicle::Eligible(*restProfile)) kv.second.groundOnConfigure = true;
					if (s_pendingCfg.insert(kv.first).second)
						Log("onebody: hull %08X new live body queued", kv.first);
				}
				//placing or freeing a reference can reenter the registry the walk above holds,
				//so it waits until the walk is done. it belongs to the walk's own quarter second
				//cadence, not the frame, or a proxy is dropped between two walks
				PlaneGearCollision::Service();
			}
			s_configRetry -= dt;
			if (s_pendingCfg.empty() || s_configRetry > 0) return;
			s_configRetry = 0.25f;
			UInt32 readyActivation = 0;
			for (auto it = s_pendingCfg.begin(); it != s_pendingCfg.end();) {
				//a live physics owner must finish before parked configuration can claim
				//the body, keyframing it here can freeze a coast or bump in mid-air
				if (OneBodyPolicy::MotionOwnsBody(AnySessionDriving(*it),
					IsUnoccupiedCoasting(*it), IsBumped(*it))) { ++it; continue; }
				TESForm* hf = LookupForm(*it);
				TESObjectREFR* hull = hf && hf->typeID == kFormType_TESObjectREFR
					? (TESObjectREFR*)hf : nullptr;
				if (!hull) {
					s_hulls.erase(*it);
					it = s_pendingCfg.erase(it);
					continue;
				}
				if (!hull->parentCell || !hull->parentCell->IsAttached()) {
					++it;
					continue;
				}
				auto state = s_hulls.find(*it);
				bool ground = state != s_hulls.end() && state->second.groundOnConfigure;
				if (ConfigureParked(hull, ground, false)) {
					bool settle = state != s_hulls.end() && state->second.settlePending
						&& DatumSettled(state->second);
					bool stance = state != s_hulls.end() && state->second.stanceOnConfigure;
					if (state != s_hulls.end()) {
						state->second.groundOnConfigure = false;
						state->second.stanceOnConfigure = false;
						if (settle) state->second.settlePending = false;
					}
					if (OneBodyPolicy::ConsumePendingActivation(
						s_pendingActivation, hull->refID)) {
						readyActivation = hull->refID;
						s_pendingActivation = 0;
					}
					UInt32 hullID = hull->refID;
					it = s_pendingCfg.erase(it);
					if (settle) SettleNow(hullID);
					else if (stance && !AnySessionDriving(hullID)) {
						TESForm* placed = LookupForm(hullID);
						if (placed && placed->typeID == kFormType_TESObjectREFR) MotorcycleParking::Seat((TESObjectREFR*)placed);
					}
				}
				else ++it;
			}
			if (readyActivation) {
				TESForm* form = LookupForm(readyActivation);
				if (form && form->typeID == kFormType_TESObjectREFR)
					RouteHullActivation((TESObjectREFR*)form,
						PlayerCharacter::GetSingleton(), 0, nullptr, 0);
			}
		}

		//layer pair edits only affect future filter evaluations, a hull whose
		//overlaps were cached before the pairs went in stays invisible to the
		//activation caster until its filter re-evaluates
		void RefreshFilters()
		{
			for (auto& kv : s_hulls) {
				TESForm* f = LookupForm(kv.first);
				if (!f || f->typeID != kFormType_TESObjectREFR) continue;
				UInt8* worldObj = nullptr;
				NiAVObject* root = nullptr;
				UInt8* body = HkResolveBody((TESObjectREFR*)f, &worldObj, &root);
				if (body && worldObj) ThisCall<void>(kFunc_UpdateCFilter, worldObj);
			}
		}

		void RequestParkedDatum(UInt32 hullRefID)
		{
			auto state = s_hulls.find(hullRefID);
			if (state == s_hulls.end() || state->second.datumPending) return;
			state->second.datumPending = true;
			state->second.datumRetryWait = 0;
		}

		void ReleaseParked()
		{
			if (!s_hkProxyID) return;
			UInt32 hullID = s_hkProxyID;
			s_pendingCfg.insert(hullID);
			auto state = s_hulls.find(hullID);
			TESForm* f = LookupForm(s_hkProxyID);
			if (!f || f->typeID != kFormType_TESObjectREFR) return;
			if (!ConfigureParked((TESObjectREFR*)f, false, true)) {
				Log("onebody: hull %08X failed to park", hullID);
				return;
			}
			if (state != s_hulls.end()) state->second.groundOnConfigure = false;
			s_pendingCfg.erase(hullID);
		}
	}
}
