#include "nvse/GameAPI.h"
#include "camera/DrivingCameraMotion.h"
#include "drivables/PedestrianImpact.h"
#include "drivables/RaceActorCollision.h"
#include "drivables/SeatedCorpse.h"
#include "drivables/Racing.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "nvse/nvse/SafeWrite.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/MotorcycleAirControl.h"
#include "drivables/RideControls.h"
#include "dynamics/MotorcycleRiderRelease.h"
#include "drivables/MotorcycleTumbleTrace.h"
#include "drivables/HullTouchTrace.h"
#include "dynamics/RestingSuspension.h"
#include "dynamics/CanonicalPose.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/GroundEvidence.h"
#include "dynamics/SuspensionContactShadow.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "dynamics/HopperDynamics.h"
#include "dynamics/PlaneCrash.h"
#include "dynamics/RoadsideContact.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/RecoveryHeuristic.h"
#include "drivables/VehicleBailout.h"
#include "drivables/VehicleRadio.h"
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
#include "drivables/Log.h"
#include "drivables/CoreState.h"
#include "internal/HavokContactEvent.h"
#include "drivables/ParkedVehicles.h"
#include "drivables/ParkedPose.h"
#include "drivables/RiderAnim.h"
#include "drivables/VehicleRecovery.h"
#include "drivables/HavokPhysics.h"
#include "drivables/RideContinuation.h"
#include "drivables/OneBody.h"
#include "drivables/CarCrush.h"
#include "drivables/CarCrushClimb.h"
#include "drivables/TyreContactPartners.h"
#include "drivables/StuntRims.h"
#include "drivables/BumperContacts.h"
#include "drivables/RideApi.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/VehicleCombat.h"
#include "drivables/OrganicHits.h"
#include "drivables/RunOverPush.h"
#include "drivables/TravelStop.h"
#include "drivables/BicycleStability.h"
#include "src/BicycleMass.h"
#include "drivables/SupportRide.h"
#include "drivables/DeckSlopeRuntime.h"
#include "drivables/EasyBikes.h"
#include "drivables/LooseBodies.h"
#include "drivables/SupportHullFriction.h"
#include "drivables/SupportContactDiagnostics.h"
#include "drivables/SupportMeshWelding.h"
#include "drivables/SupportEnergyDiagnostics.h"
#include "drivables/TrackedRollTrace.h"

namespace Drivables {

	void PlaySuspensionThud(float vol, SuspensionSoundKind kind)
	{
		//hover support probes do not mean the hull touched the ground
		if (UsesHoverBikeThrusters(s_cfg)) return;
		if (HkRolled()) return; //a rolled body's probes still fire, silence the thunk loop
		const char* path = kind == kSuspension_Landing ? s_cfg.sndLanding
													   : (kind == kSuspension_HardBump ? s_cfg.sndHardBump : s_cfg.sndBump);
		if (!SoundDisabled(path)) {
			PlayAttachedVehicleSound(path, vol);
			return;
		}
		if (SoundDisabled(s_cfg.sndSuspension)) return;
		PlayAttachedVehicleSound(s_cfg.sndSuspension, vol);
	}

	TESObjectREFR* HkWorldObjGetParentRef(UInt8* hkObj)
	{
		if (!hkObj) return nullptr;
		UInt8* prop = *(UInt8**)(hkObj + 0x78);
		int count = *(int*)(hkObj + 0x7C);
		if (!prop || count <= 0) return nullptr;
		UInt8* node = nullptr;
		while (count-- > 0) {
			UInt32 key = *(UInt32*)prop;
			if (key == 0x1267B70) {
				UInt8* colObj = *(UInt8**)(prop + 8);
				if (colObj) node = *(UInt8**)(colObj + 8);
				break;
			}
			if (key == 0x11F4280) {
				node = *(UInt8**)(prop + 8);
				break;
			}
			prop += 0x10;
		}
		return SceneNodeGetParentRef(node);
	}

	constexpr UInt32 kFunc_ApplyAngularImpulse = 0x9B0CF0;

	static bool s_hkPoseLogged = false;
	UInt32 s_hkLeanDiag = 0;

	static float s_hkGravMeasured = 19.62f;
	float s_hkImpScale = 2.0f;
	constexpr float kPinnedMaxLinearVelocity = 19.83f;

	constexpr UInt8 kNoContactSlot = 0xFF;
	constexpr int kContactListenerSlotCount = kMaxUnoccupiedCoasts + 2 + (int)kMaxAiSessions
		+ kBumpedHullFilterSlots;
	struct HkContactListenerSlot {
		UInt32* vtbl = nullptr;
		UInt8* volatile body = nullptr;
		volatile UInt32 mode = 0;
		volatile LONG support = 0;
		volatile LONG tyres = 0;
		UInt32 proxyRefID = 0;
		UInt32 bumpedHull = 0;
		volatile LONG bumpCandidate = 0;
	};
	static HkContactListenerSlot s_hkListenerSlots[kContactListenerSlotCount];
	static volatile LONG s_hkTelemetrySlot = -1;
	static bool s_hkListenerSlotsFullLogged = false;
	static volatile LONG s_hkContactSeen = 0;
	//body whose hull met a surface this step, havok also adds contacts still a few units out
	static volatile LONG s_hkTouchBody = 0;
	//one havok step, a contact closer than its closing speed covers in one meets the surface
	constexpr float kTouchStep = 1.0f / 60.0f;
	static volatile LONG s_hkContactBiped = 0;
	static volatile LONG s_hkContactRagdoll = 0;
	static volatile LONG s_hkContactRejected = 0;
	constexpr UInt32 kBipedPartnerSlots = 8;
	static volatile LONG s_hkSlotBipedPartners[kContactListenerSlotCount][kBipedPartnerSlots] = {};
	static volatile LONG s_hkBipedWorldGen = 0;
	static UInt32 s_hkBipedFrame[kBipedPartnerSlots] = {};
	static UInt32 s_hkBipedFrameCount = 0;
	struct HkContactCapture {
		UInt32 oursBody = 0;
		UInt32 otherBody = 0;
		UInt32 point = 0;
		UInt32 layer = 0;
		UInt32 motionType = 0;
		UInt32 group = 0;
		UInt32 oursSide = 0;
		float normalX = 0;
		float normalY = 0;
		float normalZ = 0;
		float positionX = 0;
		float positionY = 0;
		float positionZ = 0;
		float gap = 0;
	};
	static volatile LONG s_hkContactCaptureState = 0;
	static HkContactCapture s_hkContactCapture;
	static HkContactCapture s_hkLastContact;
	ParkedPose s_hkHandoffPose; //coast handoff, stays with the unoccupied-coast layer
	static float s_hkGroundGuardLogCooldown = 0;
	static float s_hkContactReportTime = 0;

	constexpr float kSnagDemandMin = 0.65f;
	constexpr float kSnagSpeedMax = 1.0f;
	constexpr float kSnagSlipMin = 0.45f;
	constexpr float kSnagCandidateTime = 0.35f;
	constexpr float kSnagProbePeriod = 0.125f;
	constexpr float kSnagAssistDuration = 0.35f;
	constexpr float kSnagRetryDelay = 1.0f;
	enum SnagGateMask : UInt32 {
		kSnagGateBody = 1u << 0,
		kSnagGateVehicle = 1u << 1,
		kSnagGateInput = 1u << 2,
		kSnagGateMotion = 1u << 3,
		kSnagGateSupport = 1u << 4,
		kSnagGateEnvironment = 1u << 5,
		kSnagGateLanding = 1u << 6,
		kSnagGateAttitude = 1u << 7
	};

	UInt8* HkResolveBody(TESObjectREFR* ref, UInt8** outWorldObj, NiAVObject** outRoot)
	{
		*outRoot = nullptr;
		*outWorldObj = nullptr;
		NiAVObject* root = ref ? ref->GetRefNiNode() : nullptr;
		bhkNiCollisionObject* collision = root ? root->m_collisionObject : nullptr;
		bhkWorldObject* worldObj = collision ? collision->worldObj : nullptr;
		hkpWorldObject* body = worldObj
			? (hkpWorldObject*)worldObj->refObject
			: nullptr;
		if (!body || body->collisionType != 1) return nullptr;
		*outRoot = root;
		*outWorldObj = (UInt8*)worldObj;
		return (UInt8*)body;
	}

	UInt8* HkResolveBodyByID(UInt32 refID, UInt8** outWorldObj, NiAVObject** outRoot,
		TESObjectREFR** outRef)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		TESObjectREFR* ref = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		UInt8* body = HkResolveBody(ref, outWorldObj, outRoot);
		if (outRef) *outRef = body ? ref : nullptr;
		return body;
	}

	static ContactFilter::Side HkSideFromCdBody(UInt8* cdBody, UInt8* ours,
		UInt8** outBody = nullptr)
	{
		ContactFilter::Side side;
		if (outBody) *outBody = nullptr;
		if (!cdBody) return side;
		UInt8* root = ThisCall<UInt8*>(kFunc_CdBodyRoot, cdBody);
		if (!root) return side;
		side.layer = *(UInt32*)(root + 0x1C) & 0x7F;
		if (root[0x18] != 1) return side; //1 = entity, otherwise the owner is not a body
		UInt8* owner = root + *(SInt8*)(root + 0x10);
		if (outBody) *outBody = owner;
		side.ours = owner == ours;
		side.motionType = *(UInt8*)(owner + 0xE8); //0xE8 motion type
		return side;
	}

	static void PointVelocity(const hkpRigidBody* body, const float* point, float out[3])
	{
		const hkpMotion& motion = body->motion;
		const auto& com = motion.motionState.sweptTransform.centerOfMass1;
		float rx = point[0] - com.x, ry = point[1] - com.y, rz = point[2] - com.z;
		const hkVector4& v = motion.linVelocity;
		const hkVector4& w = motion.angVelocity;
		out[0] = v.x + w.y * rz - w.z * ry;
		out[1] = v.y + w.z * rx - w.x * rz;
		out[2] = v.z + w.x * ry - w.y * rx;
	}

	//the separating normal points from body b to body a, its w is the gap in havok units
	static bool HkContactTouches(const HavokContact::Point* point, const hkpRigidBody* ours,
		const hkpRigidBody* other, bool oursIsA)
	{
		if (!point || !ours || !other) return false;
		float separation = point->normal[3];
		if (!std::isfinite(separation)) return false;
		if (separation <= 0) return true;
		float vo[3], vt[3];
		PointVelocity(ours, point->position, vo);
		PointVelocity(other, point->position, vt);
		float along = 0;
		for (int i = 0; i < 3; i++) along += (vo[i] - vt[i]) * point->normal[i];
		float closing = oursIsA ? -along : along;
		return std::isfinite(closing) && separation <= closing * kTouchStep;
	}

	static void __fastcall HkContactAdded(void* self, void*, UInt8* ev)
	{
		HkContactListenerSlot* slot = (HkContactListenerSlot*)self;
		if (!slot || slot < s_hkListenerSlots
			|| slot >= s_hkListenerSlots + kContactListenerSlotCount || !ev)
			return;
		UInt8* ours = slot->body;
		if (!ours || *(UInt8**)(ev + 0x0C) != ours) return; //+0x0C is the entity fired for
		LONG slotIndex = (LONG)(slot - s_hkListenerSlots);
		bool telemetry = s_hkTelemetrySlot == slotIndex;
		if (telemetry) InterlockedIncrement(&s_hkContactSeen);
		UInt8* aBody = nullptr;
		UInt8* bBody = nullptr;
		ContactFilter::Side a = HkSideFromCdBody(*(UInt8**)(ev + 0x00), ours, &aBody);
		ContactFilter::Side b = HkSideFromCdBody(*(UInt8**)(ev + 0x04), ours, &bBody);
		if (telemetry && (a.layer == ContactFilter::kLayerBiped || b.layer == ContactFilter::kLayerBiped)) {
			InterlockedIncrement(&s_hkContactBiped);
		}
		if (telemetry && (a.layer == ContactFilter::kLayerDeadBiped || b.layer == ContactFilter::kLayerDeadBiped)) {
			InterlockedIncrement(&s_hkContactRagdoll);
		}
		UInt8* other = a.ours ? bBody : (b.ours ? aBody : nullptr);
		ContactFilter::Side otherSide = a.ours ? b : a;
		bool reject = ContactFilter::Reject(a, b, slot->mode)
			|| RaceActorCollision::IgnorePair(*(const hkCdBody**)(ev + 0x00), *(const hkCdBody**)(ev + 0x04))
			|| SeatedCorpse::IgnorePair(*(const hkCdBody**)(ev + 0x00), *(const hkCdBody**)(ev + 0x04));
		//monster tyres touch vehicles and their full-bump copies the world past spring travel, the springs own grip
		if (!reject && (a.ours || b.ours) && InterlockedCompareExchange(&slot->tyres, 0, 0) != 0
			&& TyreContactPartners::TyreKey(*(UInt8**)(ev + (a.ours ? 0x00 : 0x04)))) {
			if (!TyreContactPartners::Meets(*(UInt8**)(ev + (a.ours ? 0x00 : 0x04)), ours, other,
					otherSide.motionType == hkpMotion::kMotionType_FixedRigid, *(HavokContact::Point**)(ev + 0x10)))
				reject = true;
			//0xcfd800 wrote the hkufloat8 friction at +0xc
			else if (auto properties = (UInt8*)((const HavokContact::AddedEventPrefix*)ev)->properties)
				properties[0x0C] = 0;
		}
		if (!reject && other && StuntRims::Ghost(other)) reject = true;
		if (telemetry && other && otherSide.motionType == hkpMotion::kMotionType_FixedRigid) {
			//0xcfcba0 and 0xcfce80 share this prefix for manifold and toi adds
			const auto& added = *(const HavokContact::AddedEventPrefix*)ev;
			SupportContactDiagnostics::Capture((const hkpRigidBody*)ours,
				(const hkpRigidBody*)other, added.point, a.ours, reject,
				added.status == HavokContact::AddedEventPrefix::kReject,
				added.type == HavokContact::AddedEventPrefix::kToi);
		}
		if (telemetry && other) {
			const auto& added = *(const HavokContact::AddedEventPrefix*)ev;
			TrackedRollTrace::CaptureContact((const hkpRigidBody*)ours, (const hkpRigidBody*)other,
				added.body[a.ours ? 0 : 1], added.body[a.ours ? 1 : 0], added.point, a.ours,
				added.type == HavokContact::AddedEventPrefix::kToi,
				reject || added.status == HavokContact::AddedEventPrefix::kReject);
		}
		if (!reject && other && otherSide.layer == ContactFilter::kLayerDeadBiped) {
			auto point = *(HavokContact::Point**)(ev + 0x10);
			if (point) PedestrianImpact::Capture((hkpRigidBody*)ours, (hkpRigidBody*)other, point->position);
		}
		if (!reject && telemetry && other && otherSide.layer != ContactFilter::kLayerBiped
			&& InterlockedCompareExchange(&s_hkContactCaptureState, -1, 0) == 0) {
			HavokContact::Point* point = *(HavokContact::Point**)(ev + 0x10);
			s_hkContactCapture.oursBody = (UInt32)ours;
			s_hkContactCapture.otherBody = (UInt32)other;
			s_hkContactCapture.point = (UInt32)point;
			s_hkContactCapture.layer = otherSide.layer;
			s_hkContactCapture.motionType = otherSide.motionType;
			s_hkContactCapture.group = *(UInt16*)(other + 0x2E);
			s_hkContactCapture.oursSide = a.ours ? 0 : 1;
			//event +0x10 is hkContactPoint; its separating normal starts at +0x10
			s_hkContactCapture.normalX = point ? point->normal[0] : 0;
			s_hkContactCapture.normalY = point ? point->normal[1] : 0;
			s_hkContactCapture.normalZ = point ? point->normal[2] : 0;
			s_hkContactCapture.positionX = point ? point->position[0] : 0;
			s_hkContactCapture.positionY = point ? point->position[1] : 0;
			s_hkContactCapture.positionZ = point ? point->position[2] : 0;
			s_hkContactCapture.gap = point ? point->normal[3] : 0;
			InterlockedExchange(&s_hkContactCaptureState, 1);
		}
		if (!reject && telemetry && other && otherSide.layer != ContactFilter::kLayerBiped
			&& HkContactTouches(*(HavokContact::Point**)(ev + 0x10), (hkpRigidBody*)ours,
				(hkpRigidBody*)other, a.ours))
			InterlockedExchange(&s_hkTouchBody, (LONG)ours);
		//a keyframed contact partner may be a parked hull, hand the body pointer to
		//the main thread for resolution, solver context touches nothing else
		if (!reject && other && otherSide.motionType == hkpMotion::kMotionType_KeyframedRigid)
			InterlockedExchange(&slot->bumpCandidate, (LONG)other);
		if (!reject && other && slot->proxyRefID) {
			const HavokContact::Point* point = *(HavokContact::Point**)(ev + 0x10);
			LooseBodies::NoteContact(ours, other, otherSide.layer, point ? point->position : nullptr);
		}
		//a standing actor's capsule is rejected so the hull passes; resolve its refID while the body is live in the step
		if (reject && other && slot->proxyRefID && otherSide.layer == ContactFilter::kLayerBiped) {
			TESObjectREFR* ref = HkWorldObjGetParentRef(other);
			UInt32 refID = ref ? ref->refID : 0;
			LONG gen = InterlockedCompareExchange(&s_hkBipedWorldGen, 0, 0);
			if (refID && slot->body == ours) {
				for (UInt32 i = 0; i < kBipedPartnerSlots; i++) {
					LONG existing = InterlockedCompareExchange(&s_hkSlotBipedPartners[slotIndex][i], (LONG)refID, 0);
					if (!existing || existing == (LONG)refID) break;
				}
				if (slot->body != ours || InterlockedCompareExchange(&s_hkBipedWorldGen, 0, 0) != gen) {
					for (UInt32 i = 0; i < kBipedPartnerSlots; i++)
						InterlockedCompareExchange(&s_hkSlotBipedPartners[slotIndex][i], 0, (LONG)refID);
				}
			}
		}
		if (!reject) return;
		*(UInt32*)(ev + 0x20) = 1;
		if (telemetry) InterlockedIncrement(&s_hkContactRejected);
	}

	static void HkClearSlotBipedContacts(UInt8 slotIndex)
	{
		if (slotIndex >= kContactListenerSlotCount) return;
		for (UInt32 i = 0; i < kBipedPartnerSlots; i++)
			InterlockedExchange(&s_hkSlotBipedPartners[slotIndex][i], 0);
	}

	void HkResetBipedContacts()
	{
		InterlockedIncrement(&s_hkBipedWorldGen);
		for (int s = 0; s < kContactListenerSlotCount; s++)
			HkClearSlotBipedContacts((UInt8)s);
		s_hkBipedFrameCount = 0;
	}

	//drains plain refIDs published during the step without dereferencing any body pointer
	static void HkDrainBipedContacts()
	{
		s_hkBipedFrameCount = 0;
		UInt8 slotIndex = s_hkContactSlot;
		if (slotIndex >= kContactListenerSlotCount) return;
		for (UInt32 i = 0; i < kBipedPartnerSlots; i++) {
			UInt32 refID = (UInt32)InterlockedExchange(&s_hkSlotBipedPartners[slotIndex][i], 0);
			if (!refID) continue;
			bool seen = false;
			for (UInt32 k = 0; k < s_hkBipedFrameCount; k++)
				if (s_hkBipedFrame[k] == refID) seen = true;
			if (!seen) s_hkBipedFrame[s_hkBipedFrameCount++] = refID;
		}
	}

	UInt32 HkBipedContactsThisFrame(UInt32* refIDs, UInt32 max)
	{
		UInt32 count = s_hkBipedFrameCount < max ? s_hkBipedFrameCount : max;
		for (UInt32 i = 0; i < count; i++) refIDs[i] = s_hkBipedFrame[i];
		return count;
	}

	static UInt32 s_hkListenerVtbl[8] = {
		kFunc_ListenerNoOp, kFunc_ListenerNoOp, kFunc_ListenerNoOp, kFunc_ListenerNoOp,
		reinterpret_cast<UInt32>(&HkContactAdded), kFunc_ListenerNoOp, kFunc_ListenerNoOp,
		kFunc_ListenerNoOp};
	static bool HkListenerPresent(UInt8* body, HkContactListenerSlot* listener)
	{
		void** slots = *(void***)(body + 0x200);
		if (!slots) return false;
		UInt16 count = *(UInt16*)(body + 0x204);
		for (UInt16 i = 0; i < count; i++)
			if (slots[i] == listener) return true;
		return false;
	}

	static HkContactListenerSlot* HkFindBumpedHullSlot(UInt32 hullRefID)
	{
		for (int i = 0; i < kContactListenerSlotCount; i++)
			if (s_hkListenerSlots[i].bumpedHull == hullRefID)
				return &s_hkListenerSlots[i];
		return nullptr;
	}

	//a bumped hull is plain dynamic while it settles, and a walking actor's keyframed
	//skeleton colliders are infinite mass to the solver, they bulldoze it whatever it
	//weighs. filter those contacts the way the ridden hull already does, the
	//mass-limited character proxy push is untouched
	void HkAttachBumpedHullFilter(UInt8* body, UInt32 hullRefID)
	{
		if (!body || !hullRefID) return;
		HkContactListenerSlot* slot = HkFindBumpedHullSlot(hullRefID);
		if (slot) {
			if (slot->body == body && HkListenerPresent(body, slot)) return;
			//the hull body was rebuilt, the old listener died with the old body
			slot->body = nullptr;
		} else {
			for (int i = 0; i < kContactListenerSlotCount; i++)
				if (!s_hkListenerSlots[i].proxyRefID
					&& !s_hkListenerSlots[i].bumpedHull) {
					slot = &s_hkListenerSlots[i];
					break;
				}
			if (!slot) {
				if (!s_hkListenerSlotsFullLogged) {
					s_hkListenerSlotsFullLogged = true;
					Log("hk: contact listener slots exhausted");
				}
				return;
			}
		}
		slot->vtbl = s_hkListenerVtbl;
		slot->bumpedHull = hullRefID;
		slot->mode = ContactFilter::kKeyframedBiped;
		InterlockedExchange(&slot->support, 0);
		InterlockedExchange(&slot->tyres, 0);
		slot->body = body;
		MemoryBarrier();
		ThisCall<void>(kFunc_AddContactListener, body, slot);
		Log("hk: biped filter attached to bumped hull %08X", hullRefID);
	}

	void HkDetachBumpedHullFilter(UInt32 hullRefID, UInt8* currentBody)
	{
		HkContactListenerSlot* slot = HkFindBumpedHullSlot(hullRefID);
		if (!slot) return;
		//only the caller-resolved live body is safe to touch, a stale pointer
		//died with the engine's own listener list
		if (currentBody && slot->body == currentBody
			&& HkListenerPresent(currentBody, slot))
			ThisCall<void>(kFunc_RemoveContactListener, currentBody, slot);
		slot->body = nullptr;
		slot->mode = 0;
		InterlockedExchange(&slot->tyres, 0);
		slot->bumpedHull = 0;
	}

	void HkClearBumpedHullFilters()
	{
		for (int i = 0; i < kContactListenerSlotCount; i++) {
			HkContactListenerSlot& slot = s_hkListenerSlots[i];
			if (!slot.bumpedHull) continue;
			slot.body = nullptr;
			slot.mode = 0;
			InterlockedExchange(&slot.tyres, 0);
			slot.bumpedHull = 0;
		}
	}

	static void HkClearContactTelemetry(SInt32 slotIndex)
	{
		if (slotIndex < 0 || slotIndex >= kContactListenerSlotCount
			|| InterlockedCompareExchange(&s_hkTelemetrySlot, -1, slotIndex) != slotIndex)
			return;
		SupportContactDiagnostics::Reset();
		SupportHullFriction::Bind(0);
		InterlockedExchange(&s_hkListenerSlots[slotIndex].support, 0);
		SupportMeshWelding::Reset();
		SupportEnergyDiagnostics::Reset();
		InterlockedExchange(&s_hkContactSeen, 0);
		InterlockedExchange(&s_hkContactBiped, 0);
		InterlockedExchange(&s_hkContactRagdoll, 0);
		InterlockedExchange(&s_hkContactRejected, 0);
		s_hkContactReportTime = 0;
		s_hkLastContact = HkContactCapture();
		s_hkLastContactAge = 1000.0f;
		InterlockedExchange(&s_hkTouchBody, 0);
		s_hkLastTouchAge = 1000.0f;
	}

	static UInt8* HkCurrentProxyBody()
	{
		TESObjectREFR* ref = s_hkProxyID ? (TESObjectREFR*)LookupForm(s_hkProxyID) : nullptr;
		if (!ref || ref->typeID != kFormType_TESObjectREFR) return nullptr;
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		return HkResolveBody(ref, &worldObj, &root);
	}

	void HkDropContactListener()
	{
		RaceActorCollision::Forget(s_hkProxyID);
		UInt8 slotIndex = s_hkContactSlot;
		s_hkContactSlot = kNoContactSlot;
		if (slotIndex >= kContactListenerSlotCount) return;
		HkContactListenerSlot& slot = s_hkListenerSlots[slotIndex];
		if (!s_hkProxyID || slot.proxyRefID != s_hkProxyID) return;
		HkClearContactTelemetry(slotIndex);
		UInt8* body = HkCurrentProxyBody();
		if (body && body == slot.body && HkListenerPresent(body, &slot)) {
			ThisCall<void>(kFunc_RemoveContactListener, body, &slot);
			Log("hk: contact listener detached from %08X slot %u", (UInt32)body,
				slotIndex);
		}
		slot.body = nullptr;
		slot.mode = 0;
		InterlockedExchange(&slot.tyres, 0);
		slot.proxyRefID = 0;
		InterlockedExchange(&slot.bumpCandidate, 0);
		MemoryBarrier();
		HkClearSlotBipedContacts(slotIndex);
	}

	void HkHandOffContactListener()
	{
		UInt8 slotIndex = s_hkContactSlot;
		if (slotIndex < kContactListenerSlotCount
			&& s_hkListenerSlots[slotIndex].proxyRefID == s_hkProxyID) {
			HkClearContactTelemetry(slotIndex);
			Log("hk: contact listener handed to coast body %08X slot %u",
				(UInt32)s_hkListenerSlots[slotIndex].body, slotIndex);
		}
		s_hkContactSlot = kNoContactSlot;
	}

	static void HkSyncContactListener(UInt8* body, UInt32 mode, bool telemetry, bool support, bool tyres, bool raceActors)
	{
		if (!body || (!mode && !support && !tyres && !raceActors)) {
			HkDropContactListener();
			return;
		}
		UInt8 slotIndex = s_hkContactSlot;
		HkContactListenerSlot* slot = slotIndex < kContactListenerSlotCount
			? &s_hkListenerSlots[slotIndex]
			: nullptr;
		if (slot && slot->proxyRefID == s_hkProxyID && slot->body == body
			&& HkListenerPresent(body, slot)) {
			slot->mode = mode;
			InterlockedExchange(&slot->support, support ? 1 : 0);
			InterlockedExchange(&slot->tyres, tyres ? 1 : 0);
			if (telemetry) {
				InterlockedExchange(&s_hkTelemetrySlot, slotIndex);
				SupportHullFriction::Bind(support ? reinterpret_cast<std::uintptr_t>(body) : 0);
			}
			return;
		}
		if (slot) HkDropContactListener();
		for (slotIndex = 0; slotIndex < kContactListenerSlotCount; slotIndex++)
			if (!s_hkListenerSlots[slotIndex].proxyRefID
				&& !s_hkListenerSlots[slotIndex].bumpedHull) break;
		if (slotIndex >= kContactListenerSlotCount) {
			if (!s_hkListenerSlotsFullLogged) {
				s_hkListenerSlotsFullLogged = true;
				Log("hk: contact listener slots exhausted");
			}
			return;
		}
		s_hkListenerSlotsFullLogged = false;
		slot = &s_hkListenerSlots[slotIndex];
		slot->vtbl = s_hkListenerVtbl;
		InterlockedExchange(&slot->bumpCandidate, 0);
		slot->proxyRefID = s_hkProxyID;
		slot->mode = mode;
		InterlockedExchange(&slot->support, support ? 1 : 0);
		InterlockedExchange(&slot->tyres, tyres ? 1 : 0);
		slot->body = body;
		MemoryBarrier();
		ThisCall<void>(kFunc_AddContactListener, body, slot);
		s_hkContactSlot = slotIndex;
		if (telemetry) {
			InterlockedExchange(&s_hkTelemetrySlot, slotIndex);
			SupportHullFriction::Bind(support ? reinterpret_cast<std::uintptr_t>(body) : 0);
		}
		Log("hk: contact listener attached to %08X slot %u coast %u", (UInt32)body,
			slotIndex, s_cur->passiveMotion ? 1u : 0u);
	}

	static void HkDrainContactCounters(float dt)
	{
		s_hkLastContactAge += dt;
		if (s_hkLastContactAge > 1000.0f) s_hkLastContactAge = 1000.0f;
		s_hkLastTouchAge += dt;
		if (s_hkLastTouchAge > 1000.0f) s_hkLastTouchAge = 1000.0f;
		{
			LONG touched = InterlockedExchange(&s_hkTouchBody, 0);
			UInt8 slotIndex = s_hkContactSlot;
			UInt8* body = slotIndex < kContactListenerSlotCount ? s_hkListenerSlots[slotIndex].body : nullptr;
			if (touched && touched == (LONG)body) s_hkLastTouchAge = 0;
		}
		if (InterlockedCompareExchange(&s_hkContactCaptureState, -1, 1) == 1) {
			HkContactCapture capture = s_hkContactCapture;
			InterlockedExchange(&s_hkContactCaptureState, 0);
			UInt8 slotIndex = s_hkContactSlot;
			UInt8* body = slotIndex < kContactListenerSlotCount
				? s_hkListenerSlots[slotIndex].body
				: nullptr;
			if (capture.oursBody == (UInt32)body) {
				s_hkLastContact = capture;
				s_hkLastContactAge = 0;
			}
		}
		s_hkContactReportTime += dt;
		if (s_hkContactReportTime < 2.0f) return;
		s_hkContactReportTime = 0;
		LONG seen = InterlockedExchange(&s_hkContactSeen, 0);
		LONG biped = InterlockedExchange(&s_hkContactBiped, 0);
		LONG ragdoll = InterlockedExchange(&s_hkContactRagdoll, 0);
		LONG rejected = InterlockedExchange(&s_hkContactRejected, 0);
		UInt8 slotIndex = s_hkContactSlot;
		UInt32 mode = slotIndex < kContactListenerSlotCount
			? s_hkListenerSlots[slotIndex].mode
			: 0;
		if (seen) Log("hk: contacts %ld biped %ld ragdoll %ld rejected %ld mode %u "
					  "last other %08X layer %u motion %u n %.2f/%.2f/%.2f age %.1f",
			seen, biped, ragdoll, rejected, mode, s_hkLastContact.otherBody,
			s_hkLastContact.layer, s_hkLastContact.motionType,
			s_hkLastContact.normalX, s_hkLastContact.normalY,
			s_hkLastContact.normalZ, s_hkLastContactAge);
	}

	UInt32 HkRecentPlayerContact()
	{
		//compare the drained identities only; solver-owned pointers are never dereferenced here.
		if (!s_playerSession.hkBody || s_playerSession.hkLastContactAge > .3f
			|| s_hkLastContact.oursBody != (UInt32)s_playerSession.hkBody) return 0;
		for (const auto& other : s_aiSessions)
			if (other.driveActive && other.hkBody && s_hkLastContact.otherBody == (UInt32)other.hkBody)
				return other.vehRefID;
		return 0;
	}
	static void HkLogWheelProbes()
	{
		const char* name[4] = {"FL", "FR", "RL", "RR"};
		for (int w = 0; w < 4; w++)
			Log("hkQ: %s n%u hit %u%u%u%u%u%u%u owner %08X/%08X/%08X/%08X/%08X/%08X/%08X body %08X/%08X/%08X/%08X/%08X/%08X/%08X z %.1f/%.1f/%.1f/%.1f/%.1f/%.1f/%.1f",
				name[w], s_wheelProbeCount[w],
				s_wheelProbeHit[w][0] ? 1 : 0, s_wheelProbeHit[w][1] ? 1 : 0,
				s_wheelProbeHit[w][2] ? 1 : 0, s_wheelProbeHit[w][3] ? 1 : 0,
				s_wheelProbeHit[w][4] ? 1 : 0, s_wheelProbeHit[w][5] ? 1 : 0,
				s_wheelProbeHit[w][6] ? 1 : 0,
				s_wheelProbeOwner[w][0], s_wheelProbeOwner[w][1],
				s_wheelProbeOwner[w][2], s_wheelProbeOwner[w][3],
				s_wheelProbeOwner[w][4], s_wheelProbeOwner[w][5], s_wheelProbeOwner[w][6],
				(UInt32)s_wheelProbeBody[w][0], (UInt32)s_wheelProbeBody[w][1],
				(UInt32)s_wheelProbeBody[w][2], (UInt32)s_wheelProbeBody[w][3],
				(UInt32)s_wheelProbeBody[w][4], (UInt32)s_wheelProbeBody[w][5], (UInt32)s_wheelProbeBody[w][6],
				s_wheelProbeZ[w][0], s_wheelProbeZ[w][1], s_wheelProbeZ[w][2],
				s_wheelProbeZ[w][3], s_wheelProbeZ[w][4], s_wheelProbeZ[w][5], s_wheelProbeZ[w][6]);
	}

	static UInt8 PackMotionVelocity(float velocity)
	{
		UInt8 packed = 0;
		ThisCall<UInt8*>(0xCA9360, &packed, &velocity);
		return packed;
	}

	static bool RepairKnownProxySpeedPin(hkpMotion& motion)
	{
		if (s_cfg.proxyMaxLinearVelocity <= 0) return false;
		UInt8 pinned = PackMotionVelocity(kPinnedMaxLinearVelocity);
		if (motion.motionState.maxLinearVelocity != pinned) return false;
		motion.motionState.maxLinearVelocity =
			PackMotionVelocity(s_cfg.proxyMaxLinearVelocity);
		return true;
	}

	static bool RestoreProxyDynamicMotion(NiAVObject* root, UInt8* worldObj,
		UInt8* body)
	{
		hkpRigidBody* rigid = (hkpRigidBody*)body;
		hkpMotion* saved = rigid->motion.savedMotion;
		bhkNiCollisionObject* collision = root ? root->m_collisionObject : nullptr;
		if (!collision || !worldObj) return false;
		UInt8 savedType = saved ? saved->type : 0xFF;
		UInt8 savedMax = saved ? saved->motionState.maxLinearVelocity : 0;
		bool repaired = saved && RepairKnownProxySpeedPin(*saved);
		//dynamic is the engine's preserve-the-stored-concrete-type request. asking for
		//box rebuilds a saved sphere motion and retains the 19.83 cap
		collision->SetMotionType(hkpMotion::kMotionType_Dynamic,
			(bhkRigidBody*)worldObj, true);
		bool liveRepaired = RepairKnownProxySpeedPin(rigid->motion);
		Log("hk: restored saved dynamic motion type %u -> %u maxLinear %02X -> %02X massInv %g repaired %u/%u",
			savedType, rigid->motion.type, savedMax,
			rigid->motion.motionState.maxLinearVelocity, rigid->motion.bodyMassInv,
			repaired ? 1u : 0u, liveRepaired ? 1u : 0u);
		return rigid->motion.type < hkpMotion::kMotionType_KeyframedRigid
			&& rigid->motion.bodyMassInv > 0;
	}

	UInt32 VehicleFilterInfo(TESObjectREFR* veh, UInt8 layer)
	{
		//the group must be a pure function of the hull. a driver-derived group is
		//bank and timing dependent, a body filtered under one answer while its spring
		//rays ask under another stops them skipping their own hull and launches the car
		//on spawn. two cars must also never share one group or the narrowphase skips the pair
		UInt32 info = layer;
		if (veh && veh->IsActor()) {
			((UInt32 * (__thiscall*)(Actor*, UInt32*)) kAddr_GetActorFilterInfo)(
				(Actor*)veh, &info);
		} else if (veh && s_playerSession.driveActive
			&& veh->refID == s_playerSession.vehRefID) {
			//the player's hull keeps the player's group, the 1st person capsule sits
			//inside the cabin and must stay filtered against its own car
			Actor* pc = (Actor*)PlayerCharacter::GetSingleton();
			if (pc) ((UInt32 * (__thiscall*)(Actor*, UInt32*)) kAddr_GetActorFilterInfo)(
				pc, &info);
		} else if (veh) {
			//every other hull wears a deterministic synthetic group from its ref, in
			//a range the engine's sequential allocator never reaches
			info = (0x4000u | (veh->refID & 0x3FFFu)) << 16;
		}
		return (info & 0xFFFF0000) | layer;
	}

	bool HkActive() { return s_hkLive && s_hkBody != nullptr; }
	bool HkRolled() { return HkActive() && SupportRide::Up(s_hkFrame.upDot) < 0.6f; }

	void HkLogPose(const char* tag, TESObjectREFR* veh)
	{
		UInt8* root = GetVehicleNode(veh);
		float rootZ = 0, rootPitch = 0, leanLocZ = 0, leanPitch = 0, chasZ = 0, chasLocZ = 0;
		if (root) {
			NiAVObject* ro = (NiAVObject*)root;
			rootZ = ro->m_transformWorld.translate.z;
			const float* R = &ro->m_transformWorld.rotate.cr[0][0];
			rootPitch = asinf(R[7] < -1.0f ? -1.0f : (R[7] > 1.0f ? 1.0f : R[7])) * 57.29578f;
			UInt8* lean = SpliceNode(root, "Bip01", "##DrvLean");
			if (lean) {
				leanLocZ = ((float*)(lean + 0x58))[2];
				float* lm = (float*)(lean + 0x34);
				float s = lm[7] < -1.0f ? -1.0f : (lm[7] > 1.0f ? 1.0f : lm[7]);
				leanPitch = asinf(s) * 57.29578f;
				UInt8** kids = *(UInt8***)(lean + 0xA0);
				if (kids && kids[0]) {
					chasZ = ((NiAVObject*)kids[0])->m_transformWorld.translate.z;
					chasLocZ = ((float*)(kids[0] + 0x58))[2];
				}
			}
		}
		Log("hkP[%s]: vehZ %.1f rot %.1f/%.1f/%.1f rootZ %.1f rootPitch %.1f leanLocZ %.1f leanPitch %.1f chasZ %.1f chasLocZ %.1f wheelXl %.1f/%.1f/%.1f/%.1f bodyOff %.1f rigDrop %.1f pitchApply %.1f",
			tag, veh->position.z,
			veh->rotation.x * 57.29578f, veh->rotation.y * 57.29578f, veh->rotation.z * 57.29578f,
			rootZ, rootPitch, leanLocZ, leanPitch, chasZ, chasLocZ,
			s_cur->springs.fWheelXl[0], s_cur->springs.fWheelXl[1], s_cur->springs.fWheelXl[2], s_cur->springs.fWheelXl[3],
			s_bodyOff, s_cur->mountSuspension.hkRigDrop >= 0 ? s_cur->mountSuspension.hkRigDrop : s_cur->mountSuspension.rigDropAuto, s_fPitchApply);
		//the actual rendered geometry: everything else measured is skeleton structure, the
		//shapes ride the animated pose between the bones and the mesh
		if (root) {
			const char* probes[4] = {"CorvegaBodyBody", "BuggyBodyBase", "Body", "Base"};
			char gbuf[320];
			int glen = 0;
			for (int i = 0; i < 4; i++) {
				UInt8* obj = ((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)(root, probes[i]);
				if (obj)
					glen += sprintf_s(gbuf + glen, sizeof(gbuf) - glen,
						" %s w%.1f l%.1f f%08X s%.3f",
						probes[i], ((NiAVObject*)obj)->m_transformWorld.translate.z,
						((float*)(obj + 0x58))[2], ((NiAVObject*)obj)->m_flags,
						((NiAVObject*)obj)->m_transformLocal.scale);
			}
			Log("hkM[%s]:%s", tag, glen ? gbuf : " none found");
		}
		//ancestry: whatever renders above the measured root carries any offset the chain
		//below cannot explain
		if (root) {
			UInt8* up = root;
			char buf[256];
			int len = 0;
			for (int i = 0; i < 4 && up; i++) {
				const char* nm = *(const char**)(up + 0x8);
				float wz = ((NiAVObject*)up)->m_transformWorld.translate.z;
				float lz = ((float*)(up + 0x58))[2];
				len += sprintf_s(buf + len, sizeof(buf) - len, " %s w%.1f l%.1f |",
					nm ? nm : "?", wz, lz);
				up = *(UInt8**)(up + 0x18);
			}
			Log("hkA[%s]:%s", tag, buf);
		}
		//splice chain audit: count ##DrvLean nodes stacked above Bip01. more than one means
		//every writer is inserting a fresh splice and the offsets accumulate frame over frame
		if (root) {
			UInt8* lean = SpliceNode(root, "Bip01", "##DrvLean");
			UInt32 chain = 0;
			UInt8* walk = lean;
			while (walk && chain < 200) {
				const char* nm = *(const char**)(walk + 0x8);
				if (!nm || !strstr(nm, "##DrvLean")) break;
				chain++;
				walk = *(UInt8**)(walk + 0x18); //parent
			}
			NiAVObject* ro = (NiAVObject*)root;
			Log("hkP[%s]: root %p flags %08X scale %.3f lean %p chain %u",
				tag, root, ro->m_flags, ro->m_transformLocal.scale, lean, chain);
		}
	}

	static bool HkGroundZ(TESObjectREFR* veh, float* outZ)
	{
		UInt32 fi = VehicleFilterInfo(veh, 37);
		float top = veh->position.z + 150.0f;
		float castLen = 800.0f;
		float frac = 1.0f;
		UInt32 hitActor = 0;
		if (!ProbeRay(veh->position.x, veh->position.y, top,
				veh->position.x, veh->position.y, top - castLen, fi, &frac, &hitActor)
			|| hitActor)
			return false;
		float ground = top - frac * castLen;
		if (fabsf(ground - veh->position.z) > 120.0f) return false;
		*outZ = ground;
		return true;
	}

	static void HkResetSnag()
	{
		s_snag = SnagRuntime();
		s_cur->beached = BeachedAssist::State();
		s_snagRampNear = false;
		s_snagProbeCount = s_snagAssistCount = 0;
	}

	void HkSpawnProxy(TESObjectREFR* veh, bool captureBaselines,
		bool force)
	{
		s_hkSunkTime = 0;
		if (captureBaselines) s_cur->hkGroundRejectLogs = 0;
		HkFollowerDespawn();
		HkDropContactListener();
		HkResetSnag();
		s_hkRollover = HavokBody::PhysicalRolloverState();
		s_cur->motorcycleSideFallTime = 0;
		s_cur->motorcycleAirBoostReleased = false;
		s_cur->motorcycleLanding = {};
		s_hkProxyID = 0;
		s_hkLive = false;
		s_hkMassGrace = 0;
		s_hkPosePending = false;
		s_hkPoseHandoff = false;
		s_hkMountRightPending = false;
		for (int w = 0; w < 4; w++) {
			s_hkLenRest[w] = -1000.0f;
			s_hkBumpDepthPrev[w] = 0;
			s_hkBumpRate[w] = 0;
			s_hkBumpDepthValid[w] = false;
		}
		s_hkBumpFrame = HavokBody::SuspensionBumpFrame();
		if (captureBaselines)
			s_cur->mountSuspension.hkRigDrop = UsesSuspensionContactAuthority(s_cfg) ? 0 : -1.0f;
		if (s_cfg.oneBody) {
			//adopt the persistent hull rather than spawning a second body. exposed
			//rides are righted after the saved dynamic motion has been restored
			UInt32 hullID = OneBody::HullFor(veh->refID);
			TESForm* f = hullID ? LookupForm(hullID) : nullptr;
			if (f && f->typeID == kFormType_TESObjectREFR
				&& ((TESObjectREFR*)f)->parentCell) {
				s_hkProxyID = hullID;
				Log("hk: onebody hull %08X adopted for %08X, ref rot %.3f/%.3f/%.3f", hullID, veh->refID,
					((TESObjectREFR*)f)->rotation.x, ((TESObjectREFR*)f)->rotation.y, ((TESObjectREFR*)f)->rotation.z);
			} else Log("hk: onebody hull missing for %08X", veh->refID);
			return;
		}
		Actor* actor = veh && veh->IsActor() ? (Actor*)veh : nullptr;
		if (!actor) return;
		if ((!s_cfg.havokDrive && !force) || !s_cfg.proxyLow) return;
		if (captureBaselines) {
			bool handed = false;
			if (CanonicalParkedEnabled()) {
				//the committed pose was superseded at mount commit, its shell rotation
				//rides the module handoff instead of FindParkedPose
				HavokBody::Rotation hr;
				if (ParkedPoseMountHandoff(veh->refID, hr)) {
					s_hkHandoffPose = ParkedPose();
					s_hkHandoffPose.bodyRotation = hkQuaternion(hr.x, hr.y, hr.z, hr.w);
					s_hkHandoffPose.fromProxy = true; //skips the ground snap below
					s_hkPosePending = true;
					s_hkPoseHandoff = true;
					handed = true;
				}
			}
			if (!handed)
				if (const ParkedPose* pose = FindParkedPose(actor)) {
					s_hkHandoffPose = *pose;
					s_hkPosePending = true;
					s_hkPoseHandoff = true;
				}
		}
		//mid-drive respawns deliberately seed NO attitude: the presented visual at a
		//recovery or tunnel escape carries the wreck stance, and stamping it onto the
		//fresh body re-bakes the damage the reset just cleared. ref yaw plus the springs
		//is the baseline
		HkLogPose(captureBaselines ? "parked" : "respawn", veh);
		s_hkPoseLogged = false;
		s_hkLeanDiag = 0;
		//baselines are the PARKED render truth. a mid-drive respawn (reset key, tunnel
		//escape) must reuse the mount's capture: the current render carries crash state,
		//and re-capturing it bakes the wreck stance in, compounding with every reset
		if (captureBaselines) {
			//an old save can hand us a parked actor floating or sunk relative to the
			//ground, capturing that pose bakes the corruption into the driving stance
			{
				UInt32 gfi = 0;
				((UInt32 * (__thiscall*)(Actor*, UInt32*)) kAddr_GetActorFilterInfo)(actor, &gfi);
				gfi = (gfi & 0xFFFF0000) | 37;
				float gfrac = 1.0f;
				UInt32 gactor = 0;
				float gtop = veh->position.z + 150.0f;
				if (ProbeRay(veh->position.x, veh->position.y, gtop,
						veh->position.x, veh->position.y, gtop - 750.0f, gfi, &gfrac, &gactor)
					&& !gactor) {
					float gz = gtop - gfrac * 750.0f;
					if (fabsf(veh->position.z - gz) > 35.0f) {
						Log("hk: parked pose implausible (actor %.1f above ground), skipping baseline capture",
							veh->position.z - gz);
						s_hkMountAlignValid = false;
						s_hkWheelParkValid = false;
						goto captureDone;
					}
				}
			}
			//the parked Base z is the stance truth for the rig's native bounce channel.
			//with sequences frozen nothing wipes node locals, so any residual writer
			//accumulates unless the lean re-asserts this absolutely every frame
			s_hkBaseRestValid = false;
			if (UInt8* root = GetVehicleNode(veh))
				if (UInt8* base = ((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)(root, "Base")) {
					//a live capture blesses whatever residual writers left in the
					//node, a model whose mesh hangs raw under Base pins the rest
					s_hkBaseRest = s_cfg.baseRest > -900.0f
						? s_cfg.baseRest
						: ((float*)(base + 0x58))[2];
					s_hkBaseRestValid = true;
				}
		captureDone:;
		}
		TESForm* proxy = LookupForm(SiblingFormID(veh, s_cfg.proxyLow));
		if (!proxy) {
			Log("hk: proxy form %06X not found", s_cfg.proxyLow);
			return;
		}
		TESObjectREFR* ref = ((TESObjectREFR * (__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float)) kAddr_PlaceAtMe)(veh, proxy, 1, 0, 0, 0);
		if (!ref) {
			Log("hk: proxy spawn failed");
			return;
		}
		//proxy hull is x forward, the actor convention is y forward
		ref->rotation.z = veh->rotation.z - 1.57079633f;
		//spawn on the true ground: a vehicle left sunk or floating by an earlier session
		//would eject the hull out of the terrain on every mount
		float ground = 0;
		if ((!s_hkPosePending || !s_hkHandoffPose.fromProxy) && HkGroundZ(veh, &ground))
			ref->position.z = ground + 6.0f;
		s_hkProxyID = ref->refID;
		Log("hk: proxy %08X spawned for %08X form %06X at z %.1f (veh %.1f, pose %u)",
			s_hkProxyID, veh->refID, s_cfg.proxyLow, ref->position.z, veh->position.z,
			s_hkPosePending ? 1 : 0);
	}

	void HkDespawnProxy(bool settlePlayerHull)
	{
		BicycleMass::Release(s_hkProxyID, s_cfg);
		if (s_cur == &s_playerSession) SupportEnergyDiagnostics::Reset();
		if (s_cur == &s_playerSession) SupportMeshWelding::Reset();
		s_cur->departingRiderID = s_cur->departingRiderGroup = 0;
		PedestrianImpact::Forget(s_vehRefID);
		HkFollowerDespawn();
		HkDropContactListener();
		HkResetSnag();
		if (s_hkProxyID) {
			if (OneBody::IsHull(s_hkProxyID)) {
				UInt32 hull = s_hkProxyID;
				//an ai ride or unsettled player exit can end mid-stride, toppling or in the air, its hull carries on from there instead of keeping that pose
				bool settle = (settlePlayerHull || s_cur != &s_playerSession)
					&& !s_cfg.boat && !s_cfg.fixedWing && !UsesRotorcraftPresentation(s_cfg)
					&& !IsVtolAircraft(s_cfg);
				float linear[3] = {}, angular[3] = {};
				if (settle) {
					UInt8* worldObj = nullptr;
					NiAVObject* root = nullptr;
					if (UInt8* liveBody = HkResolveBodyByID(hull, &worldObj, &root)) {
						const hkpMotion& motion = ((hkpRigidBody*)liveBody)->motion;
						linear[0] = motion.linVelocity.x, linear[1] = motion.linVelocity.y, linear[2] = motion.linVelocity.z;
						angular[0] = motion.angVelocity.x, angular[1] = motion.angVelocity.y, angular[2] = motion.angVelocity.z;
					}
				}
				OneBody::ReleaseParked(); //the hull outlives every session
				if (settle) OneBody::SettleAfterRide(hull, linear, angular);
			} else {
				TESForm* f = LookupForm(s_hkProxyID);
				if (f && f->typeID == kFormType_TESObjectREFR)
					DeleteTemporaryReference((TESObjectREFR*)f);
				Log("hk: proxy %08X despawned", s_hkProxyID);
			}
		}
		s_hkProxyID = 0;
		s_hkLive = false;
		s_hkBody = nullptr;
		s_hkWorldObj = nullptr;
		s_hkRoot = nullptr;
		s_hkRef = nullptr;
		s_hkPosePending = false;
		s_hkPoseHandoff = false;
		s_hkMountRightPending = false;
		s_hkRollover = HavokBody::PhysicalRolloverState();
		s_cur->motorcycleSideFallTime = 0;
		s_cur->motorcycleAirBoostReleased = false;
		s_cur->motorcycleLanding = {};
		s_hkPrevCmdValid = false;
		s_hkPrevVzValid = false;
		s_cur->hkSuspensionDiagBody = s_cur->hkSuspensionDiagFrame = 0;
		s_cur->hkSuspensionDiagImpulse = s_cur->hkSuspensionDiagDeltaRaw = 0;
		s_hkPinnedTime = 0;
		s_hkPinnedFloor = 0;
		s_hkPinnedCooldown = 0;
		s_cur->riderSeat.lift = 0;
		s_hkPresZ = 0;
		s_hkPresVel = 0;
		//-1000 is the compression sentinel the suspension reads as no previous sample.
		//left at a stale value the first supported frame differentiates against another
		//pose entirely, clamps to the -3 m/s rail and lands about two thirds of a corner's
		//weight as damping on the frame the body goes live
		for (int w = 0; w < 4; w++) {
			s_hkDuSmooth[w] = 0;
			s_hkSuspN[w] = 0;
			s_hkLenRest[w] = -1000.0f;
			s_hkBumpDepthPrev[w] = 0;
			s_hkBumpRate[w] = 0;
			s_hkBumpDepthValid[w] = false;
		}
		s_hkBumpFrame = HavokBody::SuspensionBumpFrame();
	}

	bool HkReleaseDriverFilter()
	{
		if (!HkActive() || !s_hkWorldObj) return false;
		hkpRigidBody* rigid = (hkpRigidBody*)s_hkBody;
		rigid->layerType = LAYER_CAMERAPICK;
		rigid->group = s_cur->departingRiderGroup;
		rigid->filterFlags &= ~(hkpWorldObject::kFilterFlag_Linked
			| hkpWorldObject::kFilterFlag_NoCollision);
		((bhkWorldObject*)s_hkWorldObj)->UpdateCollisionFilter();
		return true;
	}

	void HkFollowerDespawn()
	{
		if (s_hkFollowID) {
			TESForm* f = LookupForm(s_hkFollowID);
			if (f && f->typeID == kFormType_TESObjectREFR) {
				TESObjectREFR* ref = (TESObjectREFR*)f;
				DeleteTemporaryReference(ref);
			}
			Log("hk: follower %08X despawned", s_hkFollowID);
			s_cur->hkFollowSolverOwned = false;
			s_cur->hkTumblePrevValid = false;
		}
		s_hkFollowID = 0;
		s_hkFollowLive = false;
		s_hkFollowPrevValid = false;
	}

	//dev diagnostic: in-frame position ring, the jump dump
	//names the two anchors the silent write landed between
	struct BisectSample {
		UInt32 seq;
		UInt32 refID;
		const char* tag;
		NiVector3 ref;
		NiVector3 body;
		NiVector3 phantom;
		void* proxy;
		UInt8 haveBody;
		UInt8 havePhantom;
	};
	static BisectSample s_bisectRing[48];
	static UInt32 s_bisectSeq = 0;

	bool HkBisectPhantom(TESObjectREFR* veh, NiVector3* out, void** proxyOut)
	{
		*proxyOut = nullptr;
		UInt8* cc = veh && veh->IsActor() ? GetCharCtrl((Actor*)veh) : nullptr;
		UInt8* proxy = cc ? *(UInt8**)(cc + 0x08) : nullptr;
		*proxyOut = proxy;
		UInt8* phantom = proxy ? *(UInt8**)(proxy + 0x30) : nullptr;
		if (!phantom) return false;
		const float* t = (const float*)(phantom + 0xE0); //motionState transform translate
		out->x = t[0] * kGameUnitsPerHavok;
		out->y = t[1] * kGameUnitsPerHavok;
		out->z = t[2] * kGameUnitsPerHavok;
		return true;
	}

	void HkBisectSample(const char* tag, TESObjectREFR* veh)
	{
		if (!veh || !s_cur->flightAuthority) return;
		BisectSample& s = s_bisectRing[s_bisectSeq % 48];
		s.seq = s_bisectSeq++;
		s.refID = veh->refID;
		s.tag = tag;
		s.ref = veh->position;
		s.haveBody = 0;
		if (s_hkBody) {
			const float* bx = (const float*)(s_hkBody + 0xF0);
			s.body.x = bx[12] * kGameUnitsPerHavok;
			s.body.y = bx[13] * kGameUnitsPerHavok;
			s.body.z = bx[14] * kGameUnitsPerHavok;
			s.haveBody = 1;
		}
		s.havePhantom = HkBisectPhantom(veh, &s.phantom, &s.proxy) ? 1 : 0;
	}

	void HkBisectDump(const char* reason)
	{
		Log("bisect: dump %s seq %u", reason, s_bisectSeq);
		UInt32 first = s_bisectSeq > 48 ? s_bisectSeq - 48 : 0;
		for (UInt32 i = first; i < s_bisectSeq; i++) {
			const BisectSample& s = s_bisectRing[i % 48];
			Log("bisect: #%u %s %08X ref %.0f/%.0f/%.0f body %.0f/%.0f/%.0f ph %.0f/%.0f/%.0f pr %p",
				s.seq, s.tag, s.refID, s.ref.x, s.ref.y, s.ref.z,
				s.haveBody ? s.body.x : -1.0f, s.haveBody ? s.body.y : -1.0f,
				s.haveBody ? s.body.z : -1.0f,
				s.havePhantom ? s.phantom.x : -1.0f,
				s.havePhantom ? s.phantom.y : -1.0f,
				s.havePhantom ? s.phantom.z : -1.0f, s.proxy);
		}
	}

	bool HkRecentBodyContact(float maximumAge)
	{
		return s_hkBody && s_hkLastContact.oursBody == (UInt32)s_hkBody
			&& s_hkLastContactAge < maximumAge;
	}

	bool HkRecentBodyTouch(float maximumAge, HkBodyTouch& out)
	{
		out = HkBodyTouch();
		if (!s_hkBody || !std::isfinite(maximumAge) || s_hkLastTouchAge > maximumAge) return false;
		out.age = s_hkLastTouchAge;
		if (s_hkLastContact.oursBody == (UInt32)s_hkBody && s_hkLastContactAge <= maximumAge
			&& std::isfinite(s_hkLastContact.positionX) && std::isfinite(s_hkLastContact.positionY)
			&& std::isfinite(s_hkLastContact.positionZ)) {
			out.otherBody = s_hkLastContact.otherBody;
			out.layer = s_hkLastContact.layer;
			out.x = s_hkLastContact.positionX * kGameUnitsPerHavok;
			out.y = s_hkLastContact.positionY * kGameUnitsPerHavok;
			out.z = s_hkLastContact.positionZ * kGameUnitsPerHavok;
			out.point = true;
		}
		return true;
	}

	//walker-authority vehicles have no live rigid body while ridden, a driven car's
	//hull sails straight through them. a dynamic proxy with the authored mass,
	//velocity-servo glued to the ride, gives the bike a physical presence without
	//touching the walker's movement authority, and contacts share momentum by mass
	//ratio instead of meeting an unstoppable wall. the bailout coast owns the proxy
	//form when it arms, the follower yields to it
	bool HkFollowerUpdate(TESObjectREFR* veh, float dt)
	{
		if (s_cfg.havokDrive || !s_cfg.proxyLow) return true;
		Actor* actor = veh && veh->IsActor() ? (Actor*)veh : nullptr;
		if (!actor) return true;
		if (s_hkProxyID) return true;
		if (s_hkFollowCd > 0) s_hkFollowCd -= dt;
		if (!s_hkFollowID) {
			if (s_hkFollowCd > 0) return true;
			s_hkFollowCd = 0.75f;
			TESForm* proxy = LookupForm(SiblingFormID(veh, s_cfg.proxyLow));
			if (!proxy) return true;
			const auto continuation = RideContinuation::Capture(actor);
			const auto playerContinuation = RideContinuation::CapturePlayer(veh);
			//0x5c4b30 runs eligible inventory scripts before returning the placement
			TESObjectREFR* ref = ((TESObjectREFR * (__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float)) kAddr_PlaceAtMe)(veh, proxy, 1, 0, 0, 0);
			if (playerContinuation.selected) {
				if (!RideContinuation::CurrentPlayer(playerContinuation)
					|| actor->baseProcess != continuation.process
					|| (continuation.animation && (!continuation.process || actor->baseProcess->GetAnimData() != continuation.animation))) return false;
			} else if (!RideContinuation::Current(continuation)) return false;
			if (s_hkProxyID || s_hkFollowID) return false;
			if (!ref) return true;
			//proxy hull is x forward, the actor convention is y forward
			ref->rotation.z = veh->rotation.z - 1.57079633f;
			s_hkFollowID = ref->refID;
			Log("hk: follower %08X spawned for %08X", s_hkFollowID, veh->refID);
			return true;
		}
		TESForm* f = LookupForm(s_hkFollowID);
		if (!f || f->typeID != kFormType_TESObjectREFR
			|| !((TESObjectREFR*)f)->parentCell) {
			if (s_hkFollowCd > 0) return true;
			Log("hk: follower ref lost, respawning");
			s_hkFollowID = 0;
			s_hkFollowLive = false;
			s_hkFollowPrevValid = false;
			return true;
		}
		TESObjectREFR* ref = (TESObjectREFR*)f;
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		UInt8* body = HkResolveBody(ref, &worldObj, &root);
		if (!body || !worldObj || !root) return true; //3d still streaming
		bhkRigidBody* wrapper = (bhkRigidBody*)worldObj;
		if (!s_hkFollowLive) {
			//a body the loader never added to a world collides with nothing, the
			//restore-dynamic call is the proven way in
			if (!((hkpWorldObject*)body)->pWorld) {
				((bool(__thiscall*)(UInt8*, UInt32))(*(UInt32**)worldObj)[0xE4 / 4])(worldObj, 3);
				body = HkResolveBody(ref, &worldObj, &root);
				if (!body || !worldObj || !root) return true;
				wrapper = (bhkRigidBody*)worldObj;
			}
			//a clone born keyframed from the parked hull still carries the loader's
			//saved dynamic motion at +0x1F8, restore it and retry until the mass is real
			if (*(float*)(body + 0x1AC) <= 0) {
				if (*(UInt32*)(body + 0x1F8))
					((bool(__thiscall*)(UInt8*, UInt32))(*(UInt32**)worldObj)[0xE4 / 4])(worldObj, 3);
				return true;
			}
			//near-ice like the driven car hulls, ground contact must not drag the glue
			*(float*)(body + 0x90) = 0.15f;
			//join the bike's collision group so the box ignores its own walker capsule,
			//camera-pick layer matches the driven car hulls for car-vs-bike contacts
			UInt32 fi = 0;
			((UInt32 * (__thiscall*)(Actor*, UInt32*)) kAddr_GetActorFilterInfo)(actor, &fi);
			body[0x2C] = LAYER_CAMERAPICK;
			*(UInt16*)(body + 0x2E) = (UInt16)(fi >> 16);
			body[0x2D] &= ~(0x80 | 0x40);
			ThisCall<void>(kFunc_UpdateCFilter, worldObj);
			s_hkFollowLive = true;
			hkVector4 start;
			wrapper->GetPosition(&start);
			s_hkFollowBodyStart = {start.x, start.y, start.z};
			s_hkFollowPrev = veh->position;
			s_hkFollowFramePrev = veh->position;
			s_hkFollowPrevYaw = veh->rotation.z;
			s_hkFollowSync = 0;
			s_hkFollowPrevValid = true;
			Log("hk: follower live, layer %u group %04X motion %u mass %.0f world %p",
				body[0x2C] & 0x7F, fi >> 16, *(UInt8*)(body + 0xE8),
				1.0f / *(float*)(body + 0x1AC), ((hkpWorldObject*)body)->pWorld);
			return true;
		}
		if (dt < 0.001f) return true;
		if (!s_hkFollowPrevValid) {
			hkVector4 start;
			wrapper->GetPosition(&start);
			s_hkFollowBodyStart = {start.x, start.y, start.z};
			s_hkFollowPrev = veh->position;
			s_hkFollowFramePrev = veh->position;
			s_hkFollowPrevYaw = veh->rotation.z;
			s_hkFollowPrevValid = true;
			return true;
		}
		//the body is dynamic so a rammed car shares momentum by mass ratio instead of
		//meeting an unstoppable wall, and the servo owns its motion: velocities are
		//rewritten every frame, which also absorbs the frame's gravity
		hkVector4 current;
		wrapper->GetPosition(&current);
		float tx = s_hkFollowBodyStart.x
			+ (veh->position.x - s_hkFollowPrev.x) / kGameUnitsPerHavok;
		float ty = s_hkFollowBodyStart.y
			+ (veh->position.y - s_hkFollowPrev.y) / kGameUnitsPerHavok;
		float glideLift = s_cfg.hoverBike ? s_hoverGlide.lift : 0;
		float tz = s_hkFollowBodyStart.z
			+ (veh->position.z - s_hkFollowPrev.z + glideLift) / kGameUnitsPerHavok;
		float ex = tx - current.x, ey = ty - current.y, ez = tz - current.z;
		float errGame = sqrtf(ex * ex + ey * ey + ez * ez) * kGameUnitsPerHavok;
		HavokBody::Rotation presented;
		bool havePresented = CapturePresentedBodyRotation(actor, presented);
		hkpRigidBody* rigid = (hkpRigidBody*)body;
		if (s_cur->hkFollowSolverOwned) {
			if (!s_rollover || s_rolloverRecovering) {
				//the righting fade owns the pose from here, hand back to the chase
				s_cur->hkFollowSolverOwned = false;
				s_cur->hkTumblePrevValid = false;
				s_hkFollowPrevValid = false;
				return true;
			}
			//the solver owns the wreck, the ref and the tumble pose follow the body
			NiVector3 shellPos = {
				s_hkFollowPrev.x + (current.x - s_hkFollowBodyStart.x) * kGameUnitsPerHavok,
				s_hkFollowPrev.y + (current.y - s_hkFollowBodyStart.y) * kGameUnitsPerHavok,
				s_hkFollowPrev.z + (current.z - s_hkFollowBodyStart.z) * kGameUnitsPerHavok};
			hkQuaternion bq;
			wrapper->GetRotation(&bq);
			HavokBody::Rotation rq = {bq.x, bq.y, bq.z, bq.w};
			veh->rotation.z = CanonicalPose::HeadingFromShell(rq);
			TeleportActor(actor, shellPos);
			CanonicalPose::Vec3 fwd = CanonicalPose::RotateByQuat(rq, {1, 0, 0});
			CanonicalPose::Vec3 lat = CanonicalPose::RotateByQuat(rq, {0, 1, 0});
			CanonicalPose::Vec3 up = CanonicalPose::RotateByQuat(rq, {0, 0, 1});
			constexpr float radToDeg = 57.29577951f;
			float planar = sqrtf(fwd.x * fwd.x + fwd.y * fwd.y);
			float pitch = atan2f(fwd.z, planar) * radToDeg;
			float roll = atan2f(lat.z, up.z) * radToDeg;
			float pitchRate = s_tumble.pitchRate;
			float rollRate = s_tumble.rollRate;
			if (s_cur->hkTumblePrevValid && dt > 0.001f) {
				float dp = pitch - s_cur->hkTumblePrevPitch;
				float dr = roll - s_cur->hkTumblePrevRoll;
				while (dr > 180.0f) dr -= 360.0f;
				while (dr < -180.0f) dr += 360.0f;
				pitchRate = dp / dt;
				rollRate = dr / dt;
			}
			s_cur->hkTumblePrevPitch = pitch;
			s_cur->hkTumblePrevRoll = roll;
			s_cur->hkTumblePrevValid = true;
			s_tumble.pitch = pitch;
			s_tumble.roll = roll;
			s_tumble.pitchRate = pitchRate;
			s_tumble.rollRate = rollRate;
			s_rolloverPitch = pitch;
			s_rolloverPitchVel = pitchRate;
			s_rolloverRoll = roll;
			s_rolloverVel = rollRate;
			s_hkFollowFramePrev = veh->position;
			s_hkFollowPrevYaw = veh->rotation.z;
			return true;
		}
		if (s_cur->driveActive && !s_cur->passiveMotion
			&& s_cur->flightAuthority && s_cur->flightCmdValid) {
			//authority inverted: the planner commands the shell and the ref follows it
			//through the go-live anchors, the chase below never runs
			const FlightPlanner::Command& cmd = s_cur->flightCmd;
			//full kinematic warp, not a bare mirror write: the char proxy must sit at
			//the shell every frame or an unbracketed engine readback of the lagging
			//proxy snaps the ref backwards
			NiVector3 shellPos = {
				s_hkFollowPrev.x + (current.x - s_hkFollowBodyStart.x) * kGameUnitsPerHavok,
				s_hkFollowPrev.y + (current.y - s_hkFollowBodyStart.y) * kGameUnitsPerHavok,
				s_hkFollowPrev.z + (current.z - s_hkFollowBodyStart.z) * kGameUnitsPerHavok};
			HkBisectSample("follow", veh);
			TeleportActor(actor, shellPos);
			if (cmd.mode == FlightPlanner::kStartOverlap && cmd.recoveryStep >= 1
				&& s_cur->flight.lastSafeValid) {
				//near stationary by the planner's own gate, restore the last verified
				//safe shell pose and let the next overlap verify release it
				hkVector4 target(
					s_cur->flight.lastSafePos.x / kGameUnitsPerHavok,
					s_cur->flight.lastSafePos.y / kGameUnitsPerHavok,
					s_cur->flight.lastSafePos.z / kGameUnitsPerHavok, 0);
				hkQuaternion rotation;
				if (havePresented)
					rotation = hkQuaternion(presented.x, presented.y, presented.z, presented.w);
				else wrapper->GetRotation(&rotation);
				Log("warp: lastSafe restore A %08X to %.0f/%.0f/%.0f",
					veh->refID, s_cur->flight.lastSafePos.x,
					s_cur->flight.lastSafePos.y, s_cur->flight.lastSafePos.z);
				wrapper->SetPositionAndRotation(&target, &rotation);
				hkVector4 zero(0, 0, 0, 0);
				rigid->motion.SetLinearVelocity(&zero);
				rigid->motion.SetAngularVelocity(&zero);
			} else {
				float pub = kHavokPerGameVel * 70.0f * s_hkImpScale;
				hkVector4 lv(cmd.linearVelocity.x * pub, cmd.linearVelocity.y * pub,
					cmd.linearVelocity.z * pub, 0);
				rigid->motion.SetLinearVelocity(&lv);
				//actor heading is clockwise positive, body angular z is anticlockwise
				hkVector4 av(0, 0, -cmd.yawRate, 0);
				rigid->motion.SetAngularVelocity(&av);
			}
			//yaw twist only on the slow tick: the shell rides upright, terrain pitch
			//and lean stay in the presentation, so the attitude interval stays tight
			s_hkFollowSync += dt;
			if (s_hkFollowSync >= 1.0f && havePresented) {
				s_hkFollowSync = 0;
				float n = sqrtf(presented.z * presented.z + presented.w * presented.w);
				if (n > 0.01f) {
					hkQuaternion rotation(0, 0, presented.z / n, presented.w / n);
					wrapper->SetRotation(&rotation);
				}
			}
			s_hkFollowFramePrev = veh->position;
			s_hkFollowPrevYaw = veh->rotation.z;
			HkBisectSample("follow-out", veh);
			return true;
		}
		if (errGame > 150.0f) {
			//a resync teleports the box, which is the very thing that punches rammed
			//cars, so it stays reserved for real desync (cell jump, teleport) and sits
			//clear of the displacement a heavy contact can legitimately open up
			Log("warp: follow resync %08X err %.0f body %.0f/%.0f/%.0f -> %.0f/%.0f/%.0f ref %.0f/%.0f/%.0f anchors %.0f/%.0f/%.0f | %.1f/%.1f/%.1f",
				veh->refID, errGame, current.x * kGameUnitsPerHavok,
				current.y * kGameUnitsPerHavok, current.z * kGameUnitsPerHavok,
				tx * kGameUnitsPerHavok, ty * kGameUnitsPerHavok,
				tz * kGameUnitsPerHavok, veh->position.x, veh->position.y,
				veh->position.z, s_hkFollowPrev.x, s_hkFollowPrev.y,
				s_hkFollowPrev.z, s_hkFollowBodyStart.x, s_hkFollowBodyStart.y,
				s_hkFollowBodyStart.z);
			hkVector4 target(tx, ty, tz, 0);
			hkQuaternion rotation;
			if (havePresented)
				rotation = hkQuaternion(presented.x, presented.y, presented.z, presented.w);
			else
				wrapper->GetRotation(&rotation);
			wrapper->SetPositionAndRotation(&target, &rotation);
			hkVector4 zero(0, 0, 0, 0);
			rigid->motion.SetLinearVelocity(&zero);
			rigid->motion.SetAngularVelocity(&zero);
			s_hkFollowBodyStart = {tx, ty,
				tz - glideLift / kGameUnitsPerHavok};
			s_hkFollowPrev = veh->position;
			s_hkFollowFramePrev = veh->position;
			s_hkFollowPrevYaw = veh->rotation.z;
			return true;
		}
		//pure err/dt rings at speed, the sim integrates over its own substeps not the
		//render frame, so the mismatch error scales with velocity and the next frame
		//overcorrects. feedforward at bike velocity, correct the residual at 8/s
		float fx = (veh->position.x - s_hkFollowFramePrev.x) / kGameUnitsPerHavok / dt;
		float fy = (veh->position.y - s_hkFollowFramePrev.y) / kGameUnitsPerHavok / dt;
		float fz = (veh->position.z - s_hkFollowFramePrev.z) / kGameUnitsPerHavok / dt;
		if (s_cfg.hoverBike) {
			float liftStepScale = dt > 0.05f ? 0.05f / dt : 1.0f;
			fz += s_hoverGlide.liftVelocity * liftStepScale / kGameUnitsPerHavok;
		}
		hkVector4 lv(fx + ex * 8.0f, fy + ey * 8.0f, fz + ez * 8.0f, 0);
		rigid->motion.SetLinearVelocity(&lv);
		s_hkFollowFramePrev = veh->position;
		float dyaw = veh->rotation.z - s_hkFollowPrevYaw;
		while (dyaw > 3.14159265f) dyaw -= 6.2831853f;
		while (dyaw < -3.14159265f) dyaw += 6.2831853f;
		//actor heading is clockwise positive, body angular z is anticlockwise
		hkVector4 av(0, 0, -dyaw / dt, 0);
		rigid->motion.SetAngularVelocity(&av);
		//yaw integrates from the rate, attitude drift gets squared up on a slow tick
		s_hkFollowSync += dt;
		if (s_hkFollowSync >= 1.0f && havePresented) {
			s_hkFollowSync = 0;
			hkQuaternion rotation(presented.x, presented.y, presented.z, presented.w);
			wrapper->SetRotation(&rotation);
		}
		s_hkFollowPrevYaw = veh->rotation.z;
		return true;
	}

	bool HkFramePrep(TESObjectREFR* veh, float dt)
	{
		if (s_cur == &s_playerSession) SupportMeshWelding::Reset();
		Actor* actor = veh && veh->IsActor() ? (Actor*)veh : nullptr;
		if (s_cur->hkKickDiagCooldown > 0) s_cur->hkKickDiagCooldown -= dt;
		if (s_hkGroundGuardLogCooldown > 0) s_hkGroundGuardLogCooldown -= dt;
		s_hkFrameDt = dt;
		s_hkBody = nullptr;
		s_hkWorldObj = nullptr;
		s_hkRoot = nullptr;
		s_hkRef = nullptr;
		if (!s_hkProxyID) return false;
		TESObjectREFR* ref = (TESObjectREFR*)LookupForm(s_hkProxyID);
		if (!ref || ref->typeID != kFormType_TESObjectREFR || !ref->parentCell) {
			//travel or a cell purge strands the proxy, respawn it where the vehicle is now
			//instead of silently degrading the rest of the drive to the legacy sim
			BumperContacts::Forget(s_hkProxyID);
			HkDropContactListener();
			if (s_hkRespawnCd > 0) {
				s_hkRespawnCd -= dt;
				return false;
			}
			s_hkRespawnCd = 0.75f;
			Log("hk: proxy ref lost, respawning at the vehicle");
			HkSpawnProxy(veh, false);
			return false;
		}
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		UInt8* body = HkResolveBody(ref, &worldObj, &root);
		//3d streaming in, legacy carries the frame. the entity behind the old registration is
		//gone with it, so drop before the address can be recycled under us
		if (!body) {
			BumperContacts::Forget(s_hkProxyID);
			HkDropContactListener();
			return false;
		}
		SupportEnergyDiagnostics::Begin(veh, (hkpRigidBody*)body, dt);
		//the support and tyre flags keep the listener attached while the biped filter is off
		//every session keeps its own listener slot, the pool is sized for the player,
		//every coast and every ai bank, and the parked-bump wake rides these contacts
		//the single capture mailbox belongs to the player; ai banks must not steal or drain it.
		bool contactTelemetry = s_cur == &s_playerSession && !s_cur->passiveMotion;
		bool supportContacts = contactTelemetry && s_cfg.supportRide && !s_cur->flightAuthority
			&& UsesTyreContact(s_cfg) && !UsesSuspensionContactAuthority(s_cfg);
		bool passActors = Racing::PassesActors(s_vehRefID);
		HkSyncContactListener(body, s_cfg.hkBipedContacts, contactTelemetry, supportContacts, s_cfg.monsterTruck != 0, passActors);
		if (passActors) RaceActorCollision::Bind(s_vehRefID, s_hkProxyID);
		else RaceActorCollision::Forget(s_vehRefID);
		if (contactTelemetry) TyreContactPartners::Publish(veh, s_cfg);
		BumperContacts::Bind(veh);
		{
			const float* velocity = (const float*)(body + 0x1B0);
			float published = kHavokPerGameVel * 70.0f * s_hkImpScale;
			float speed = published > 0
				? sqrtf(velocity[0] * velocity[0] + velocity[1] * velocity[1]) / published
				: 0;
			LooseBodies::Update(veh, body, speed, dt);
		}
		HkDrainBipedContacts();
		if (contactTelemetry) HkDrainContactCounters(dt);
		else {
			s_hkLastContactAge += dt;
			if (s_hkLastContactAge > 1000.0f) s_hkLastContactAge = 1000.0f;
			s_hkLastTouchAge += dt;
			if (s_hkLastTouchAge > 1000.0f) s_hkLastTouchAge = 1000.0f;
		}
		bool poseSeeded = false;
#if DRIVABLES_BUILD_MODE == 0
		if (contactTelemetry) {
			const auto& c = s_hkLastContact;
			HullTouchTrace::Contact fresh{{c.positionX, c.positionY, c.positionZ},
				{c.normalX, c.normalY, c.normalZ}, c.gap, c.oursSide == 0, c.layer};
			bool drained = s_hkLastContactAge == 0 && c.oursBody == (UInt32)body;
			HullTouchTrace::Update((hkpRigidBody*)body, drained ? &fresh : nullptr, dt);
		}
#endif
		if (!s_hkLive) {
			hkpRigidBody* rigid = (hkpRigidBody*)body;
			float massInv = rigid->motion.bodyMassInv;
			UInt8 motionType = rigid->motion.type;
			if (motionType >= hkpMotion::kMotionType_KeyframedRigid || massInv <= 0) {
				//a keyframed body from a stale cached template can still carry the loader's
				//saved dynamic motion at +0x1F8, restoring it brings back the authored mass.
				//without a saved motion the engine silently refuses the switch (0xCB6F70)
				if (s_hkMassGrace == 0)
					RestoreProxyDynamicMotion(root, worldObj, body);
				s_hkMassGrace += dt;
				if (s_hkMassGrace > 1.5f) {
					//motion type at +0xE8 within the hkpMotion at +0xE0
					Log("hk: proxy body not dynamic after %.1fs, reverting to legacy sim (motion %u layer %u flags %02X massInv %g invI %g)",
						s_hkMassGrace, rigid->motion.type, rigid->layerType & 0x7F,
						rigid->filterFlags, massInv, rigid->motion.inertia.x);
					HkDespawnProxy();
				}
				return false;
			}
			if (s_hkMassGrace > 0)
				Log("hk: body went dynamic after %.2fs grace", s_hkMassGrace);
			s_hkMassGrace = 0;
			//mounted bodies share the driver's nonzero group so its capsule ignores the hull
			//(0xC84740). coasts retain it until the departing ragdoll and capsule clear,
			//then use group zero. group word at body+0x2E, linked flag +0x2D bit 7
			UInt32 fi = VehicleFilterInfo(veh, LAYER_CAMERAPICK);
			//camera-pick keeps world/actor collision and rejects weapon/spell contacts, hullshots opens it to projectiles
			rigid->layerType = LAYER_CAMERAPICK;
			rigid->group = s_cur->passiveMotion ? s_cur->departingRiderGroup : (UInt16)(fi >> 16);
			//clear the linked flag and the authored spawn-dead no-collision flag before
			//refreshing the entity's broadphase pairs
			rigid->filterFlags &= ~(hkpWorldObject::kFilterFlag_Linked
				| hkpWorldObject::kFilterFlag_NoCollision);
			ThisCall<void>(kFunc_UpdateCFilter, worldObj);
			//aircraft hull strikes need the authored grip; cars retain their suspension-friendly slide
			rigid->friction = s_cfg.fixedWing ? PlaneCrash::kHullFriction : 0.15f;
			if (s_cfg.fixedWing) Log("plane material %08X: friction %.2f restitution %.2f",
				veh->refID, rigid->friction, rigid->restitution);
			//engine bounce is restA times restB, statics carry 0.4, author above 1
			//to feel it, the byte encoding wraps past a 2.0 product
			if (s_cfg.bodyRestitution > 0)
				rigid->restitution = s_cfg.bodyRestitution;
			//suspension torques must lever about the real centre of mass, the origin-based
			//levers inject a constant pitch couple of com-offset times weight (the nose-up).
			//bhkRigidBody vtbl +0xEC GetCenterOfMassLoc, heuristic guards local-vs-world
			__declspec(align(16)) float com[4] = {};
			((void(__thiscall*)(UInt8*, float*))(*(UInt32**)worldObj)[0xEC / 4])(worldObj, com);
			//hkpMotion vtbl +0x2C setCenterOfMassInLocal (0xC86380) keeps the transform, only the centre moves
			if (UsesAuthoredComHeight(s_cfg)) {
				float shapeZ = com[2];
				com[2] = s_cfg.dynamicsCGHeight / kGameUnitsPerHavok;
				rigid->motion.SetCenterOfMassInLocal((hkVector4*)com);
				Log("hk: com height %.0f -> %.0f units", shapeZ * kGameUnitsPerHavok, s_cfg.dynamicsCGHeight);
			}
			float cx = com[0] * kGameUnitsPerHavok, cy = com[1] * kGameUnitsPerHavok;
			if (cx > -150.0f && cx < 150.0f && cy > -150.0f && cy < 150.0f) {
				s_hkComX = cx;
				s_hkComY = cy;
			} else {
				s_hkComX = 0;
				s_hkComY = 0;
			}
			if (s_hkPosePending) {
				bhkRigidBody* rigidWrapper = (bhkRigidBody*)worldObj;
				hkQuaternion rotation = s_hkHandoffPose.bodyRotation;
				hkVector4 zero(0, 0, 0, 0);
				rigidWrapper->SetRotation(&rotation);
				rigid->motion.SetLinearVelocity(&zero);
				rigid->motion.SetAngularVelocity(&zero);
				s_hkPosePending = false;
				poseSeeded = true;
				Log("hk: restored parked body attitude for %08X", veh->refID);
			}
			s_hkLive = true;
			Log("hk: body live, layer %u group %04X mass %.0f invIz %.2e anchors %.0f/%.0f com %.1f/%.1f (raw %.1f/%.1f/%.1f)",
				rigid->layerType & 0x7F, fi >> 16, 1.0f / massInv,
				rigid->motion.inertia.z,
				s_cur->springs.fAnchorF, s_cur->springs.fAnchorR, s_hkComX, s_hkComY, com[0], com[1], com[2]);
			HkLogPose("live", veh);
		}
		BicycleMass::Apply((hkpRigidBody*)body, s_cfg, !s_cur->passiveMotion, s_hkProxyID);
		if (poseSeeded) return false; //let the collision object publish the new transform
		if (s_hkMountRightPending) {
			//a fallen hull still moving from its handoff is stood up once it lies still, one that never settles is ridden as it lies
			constexpr float kMountRightSettle = 3.0f;
			if (MountRightWaits(veh) && (s_hkMountRightWait += dt) < kMountRightSettle) return false;
			s_hkMountRightWait = 0;
			//both saved dynamic motion and the parked handoff must land before righting
			s_hkMountRightPending = false;
			MountRightResult result = RightVehicleForMount(veh);
			if (result == kMountRightApplied) return false;
			if (result == kMountRightFailed) {
				Log("hk: mount right refused after dynamic restore");
				return false;
			}
		}
		s_hkBody = body;
		s_hkWorldObj = worldObj;
		s_hkRoot = root;
		{
			const float* lvT = (const float*)(body + 0x1B0);
			float mag = sqrtf(lvT[0] * lvT[0] + lvT[1] * lvT[1] + lvT[2] * lvT[2]);
			//a long-lived proxy body can settle into an equilibrium that will not exceed
			//~2 m/s, with no contacts, no damping and nothing writing its velocity.
			//respawning the body clears it
			if (s_hkPinnedCooldown > 0) s_hkPinnedCooldown -= dt;
			//the trigger must survive the way a stuck car is actually driven: the
			//throttle gets feathered, steered against and reversed, so demand is read
			//from the drivetrain rather than the key, and the dwell tolerates gaps
			bool demand = s_actions.throttle > 0.1f || s_actions.reverse > 0.1f
				|| fabsf(s_dynamics.axleTorque) > 100.0f;
			bool able = !s_airborne && !s_rollover && !s_hkRollover.active
				&& s_jumpGrace <= 0;
			float wantSpeed = s_cfg.topSpeed * kHavokPerGameVel * 0.25f;
			//a pin is a body that will not gain speed, not a body that is merely slow. a
			//heavy vehicle pulling away sits under the ceiling for longer than the dwell,
			//and destroying its body mid launch is the clang that got blamed on the launch
			if (demand && able && mag < 22.0f && wantSpeed > 25.0f) {
				if (s_hkPinnedTime <= 0 || mag < s_hkPinnedFloor) s_hkPinnedFloor = mag;
				if (mag > s_hkPinnedFloor + 1.0f) {
					s_hkPinnedTime = 0;
					s_hkPinnedFloor = mag;
				} else s_hkPinnedTime += dt;
			} else if (mag > 24.0f || !able) s_hkPinnedTime = 0;
			if (actor && s_hkPinnedTime > 1.2f && s_hkPinnedCooldown <= 0
				&& s_cfgGlobal.autoProxyRespawn) {
				s_hkPinnedTime = 0;
				s_hkPinnedCooldown = 4.0f;
				UInt8* pcc = GetCharCtrl(actor);
				Log("hk: body stuck at %.2f hk, no gain over 1.2s of demand, respawning the proxy (cc push %.3f/%.3f/%.3f dur %.3f)",
					mag,
					pcc ? ((float*)(pcc + 0x500))[0] : 0,
					pcc ? ((float*)(pcc + 0x500))[1] : 0,
					pcc ? ((float*)(pcc + 0x500))[2] : 0,
					pcc ? *(float*)(pcc + 0x524) : 0);
				//the recovery key clears the walker's velocity and the engine push
				//channel as well as respawning the body, and only the full sequence is
				//known to cure this
				ResetWalkerChannels(actor);
				ReplaceDriveProxy(actor);
				//a fresh body met by the attitude servo and suspension of the pose it was
				//rescued from comes back bent, so it takes the drivetrain, suspension and
				//presentation reset the recovery key applies. not ResetDriveVelocity though,
				//this fires mid-drive and the vehicle keeps the speed it was carrying
				ResetDriveCommonState(actor);
				return false;
			}
		}
		s_hkRef = ref;
		//bodies born keyframed while their hull exists miss the one-shot island
		//activation event that parents this node under cell child node 4, the only
		//subtree the engine updates per frame, so the body->node->ref publish never
		//runs and the car freezes at spawn. do the listener's job ourselves,
		//0x5497A0 = GetChildNode(cell, 4), AddObject detaches the old parent itself.
		//a parentless root means cell placement has not attached the 3d yet, let
		//that finish and heal on the next frame
		if (ref->parentCell && root->m_parent) {
			NiNode* dyn = ThisCall<NiNode*>(0x5497A0, ref->parentCell);
			if (dyn && root->m_parent != dyn) {
				dyn->AddObject(root, true);
				Log("hk: proxy node reparented to the dynamic bucket for %08X", veh->refID);
			}
		}
		//gravity calibration: over frames where no linear impulse was applied, the raw
		//vertical velocity delta is pure engine gravity in our nominal units. reading 9.81
		//proves the scale, reading ~19.6 means every impulse delivers half its nominal
		float* lv = (float*)(body + 0x1B0);
		float previousVzRaw = s_hkPrevVzRaw;
		bool previousVzValid = s_hkPrevVzValid;
		//calibration samples must be true free fall: no impulses AND every wheel clear of
		//support, or contact accelerations poison the scale (it drifted to 1.4 during a
		//tunneling episode and weakened everything 30%). bounds are physical, truth ~19.6
		bool airborne = s_cur->springs.fWheelSupport[0] <= 0 && s_cur->springs.fWheelSupport[1] <= 0
			&& s_cur->springs.fWheelSupport[2] <= 0 && s_cur->springs.fWheelSupport[3] <= 0;
		if (s_hkPrevVzValid && !s_hkImpulsedThisFrame && airborne
			&& dt > 0.004f && dt < 0.1f) {
			float g = (s_hkPrevVzRaw - lv[2]) / dt / kHavokPerGameVel / 70.0f;
			if (g > 15.0f && g < 25.0f) {
				if (++s_hkFreeFrames >= 3) {
					s_hkGravMeasured += (g - s_hkGravMeasured) * 0.25f;
					float scale = s_hkGravMeasured / 9.81f;
					if (scale < 1.5f) scale = 1.5f;
					else if (scale > 2.5f) scale = 2.5f;
					s_hkImpScale = scale;
				}
			} else s_hkFreeFrames = 0;
		} else s_hkFreeFrames = 0;
		//publish the body as sim truth in real units, everything downstream reads these
		const float* B = &root->m_transformWorld.rotate.cr[0][0];
		s_hkFrame = HavokBody::FrameFromMatrix(B);
		s_fAlpha = s_hkFrame.heading;
		float pub = kHavokPerGameVel * 70.0f * s_hkImpScale;
		s_cur->planarMotion.fvWX = lv[0] / pub;
		s_cur->planarMotion.fvWY = lv[1] / pub;
		float observedVz = lv[2] / pub;
		float verticalKick = previousVzValid ? (lv[2] - previousVzRaw) / pub : 0;
		float forward = s_hkFrame.fwdX * s_cur->planarMotion.fvWX + s_hkFrame.fwdY * s_cur->planarMotion.fvWY;
		float left = s_hkFrame.leftX * s_cur->planarMotion.fvWX + s_hkFrame.leftY * s_cur->planarMotion.fvWY;
		float roadRiseSpeed = forward * tanf(s_planePitchPrev)
			+ left * tanf(s_planeRollPrev);
		float minimumSupport = s_cur->springs.fWheelSupport[0];
		for (int w = 1; w < 4; w++)
			if (s_cur->springs.fWheelSupport[w] < minimumSupport) minimumSupport = s_cur->springs.fWheelSupport[w];
		HkContactCapture contact = s_hkLastContact.oursBody == (UInt32)body
			? s_hkLastContact
			: HkContactCapture();
		float contactAge = contact.oursBody ? s_hkLastContactAge : 1000.0f;
		//the wheel plane reads a crest as flat once the front probes pass the edge, the touched face does not
		float contactRise;
		if (contactAge <= HavokBody::kGroundKickContactAge
			&& HavokBody::ContactRiseSpeed(contact.normalX, contact.normalY, contact.normalZ,
				s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY, contactRise)
			&& contactRise > roadRiseSpeed)
			roadRiseSpeed = contactRise;
		HavokBody::GroundKickInput kickInput;
		kickInput.previousVz = previousVzRaw / pub;
		kickInput.currentVz = observedVz;
		kickInput.roadRiseSpeed = roadRiseSpeed;
		kickInput.maximumDelta = s_cfg.hkGroundKickMaxDelta;
		kickInput.maximumUpSpeed = s_cfg.hkGroundKickMaxUpSpeed;
		kickInput.upDot = s_hkFrame.upDot;
		kickInput.minimumSupport = minimumSupport;
		kickInput.contactAge = contactAge;
		kickInput.contactNormalZ = contact.normalZ;
		kickInput.previousValid = previousVzValid;
		kickInput.flight = s_landingGate.flight || s_cfg.boat || s_cfg.fixedWing;
		kickInput.rollover = s_rollover || s_hkRollover.active;
		kickInput.jump = s_jumpGrace > 0;
		kickInput.landingResponse = s_landingGate.candidate || s_landCaptureTime > 0
			|| s_landReboundTime > 0 || s_landReboundPending;
		kickInput.boundLandingResponse = UsesSuspensionBumpStop(s_cfg);
		kickInput.ramp = s_snagRampNear;
		HavokBody::GroundKickResult kickResult = SupportRide::OffLevel()
			? HavokBody::GroundKickResult()
			: HavokBody::LimitGroundKick(kickInput);
		if (kickResult.clamped) {
			hkVector4 corrected(lv[0], lv[1], kickResult.velocity * pub, lv[3]);
			((hkpRigidBody*)body)->motion.SetLinearVelocity(&corrected);
			if (s_hkGroundGuardLogCooldown <= 0) {
				s_hkGroundGuardLogCooldown = 0.20f;
				Log("hk ground guard: vz %.2f>%.2f limited %.2f road %.2f support %.2f contact %.3f normalZ %.3f",
					kickInput.previousVz, observedVz, kickResult.velocity, roadRiseSpeed,
					minimumSupport, contactAge, contact.normalZ);
			}
			lv = (float*)(body + 0x1B0);
		}
		s_fVertVel = lv[2] / pub;
		s_hkPrevVzRaw = lv[2];
		s_hkPrevVzValid = true;
		s_hkImpulsedThisFrame = false;
		constexpr float kLaunchDiagnosticDelta = 8.0f;
		if ((s_cfg.dynamicsTrace || verticalKick > kLaunchDiagnosticDelta)
			&& verticalKick > 0.75f && s_cur->hkKickDiagCooldown <= 0) {
			s_cur->hkKickDiagCooldown = 0.25f;
			Log("hk kick: dvz %.2f vz %.2f>%.2f published %.2f veh %08X proxy %08X body %08X contact age %.3f other %08X point %08X layer %u motion %u group %04X side %u normal %.3f/%.3f/%.3f tick %u",
				verticalKick, previousVzRaw / pub, observedVz, s_fVertVel, veh->refID, s_hkProxyID,
				(UInt32)body, contactAge, contact.otherBody,
				contact.point, contact.layer, contact.motionType, contact.group,
				contact.oursSide, contact.normalX, contact.normalY, contact.normalZ, GetTickCount());
			Log("hk kick position: veh %08X %.1f/%.1f/%.1f contact gu %.1f/%.1f/%.1f support %.2f flight %u rollover %u ramp %u",
				veh->refID, veh->position.x, veh->position.y, veh->position.z,
				contact.positionX * kGameUnitsPerHavok, contact.positionY * kGameUnitsPerHavok,
				contact.positionZ * kGameUnitsPerHavok, minimumSupport, (unsigned)kickInput.flight,
				(unsigned)kickInput.rollover, (unsigned)kickInput.ramp);
			bool suspensionSample = s_cur->hkSuspensionDiagBody == (UInt32)body;
			Log("hk kick inputs: veh %08X frame %u dt %.6f inverseMass %.9g scale %.3f "
				"suspensionSample %u ageFrames %u impulse hk %.3f expectedDeltaVz %.3f",
				veh->refID, DrivablesFrame(), dt, ((hkpRigidBody*)body)->motion.bodyMassInv, s_hkImpScale,
				suspensionSample ? 1u : 0u, suspensionSample ? DrivablesFrame() - s_cur->hkSuspensionDiagFrame : 0,
				suspensionSample ? s_cur->hkSuspensionDiagImpulse : 0,
				suspensionSample ? s_cur->hkSuspensionDiagDeltaRaw / pub : 0);
			if (s_cfg.dynamicsTrace) HkLogWheelProbes();
		}
		s_fSpeedAlpha = -*(float*)(body + 0x1C8);
		float nz = B[6] < -1.0f ? -1.0f : (B[6] > 1.0f ? 1.0f : B[6]);
		float lz = B[7] < -1.0f ? -1.0f : (B[7] > 1.0f ? 1.0f : B[7]);
		s_fPitchApply = asinf(nz) * 57.29578f;
		s_fRollApply = asinf(lz) * 57.29578f;
		if (s_cfg.oneBody && s_cur->driveActive && !s_cur->passiveMotion
			&& s_cur->flightAuthority && s_cur->flightCmdValid) {
			HkBisectSample("prep-in", veh);
			const FlightPlanner::Command& cmd = s_cur->flightCmd;
			bhkRigidBody* wrapper = (bhkRigidBody*)worldObj;
			hkpRigidBody* rigid = (hkpRigidBody*)body;
			if (cmd.mode == FlightPlanner::kStartOverlap && cmd.recoveryStep >= 1
				&& s_cur->flight.lastSafeValid) {
				hkVector4 target(s_cur->flight.lastSafePos.x / kGameUnitsPerHavok,
					s_cur->flight.lastSafePos.y / kGameUnitsPerHavok,
					s_cur->flight.lastSafePos.z / kGameUnitsPerHavok, 0);
				hkQuaternion rotation;
				wrapper->GetRotation(&rotation);
				Log("warp: lastSafe restore B %08X to %.0f/%.0f/%.0f",
					veh->refID, s_cur->flight.lastSafePos.x,
					s_cur->flight.lastSafePos.y, s_cur->flight.lastSafePos.z);
				wrapper->SetPositionAndRotation(&target, &rotation);
				hkVector4 zero(0, 0, 0, 0);
				rigid->motion.SetLinearVelocity(&zero);
				rigid->motion.SetAngularVelocity(&zero);
				s_cur->planarMotion.fvWX = s_cur->planarMotion.fvWY = s_fVertVel = 0;
				s_hkPrevVzRaw = 0;
			} else {
				float flightPub = kHavokPerGameVel * 70.0f * s_hkImpScale;
				float bodyYawRate, headingRate;
				HavokBody::ResolveAuthoritativeYaw(cmd.yawRate,
					bodyYawRate, headingRate);
				hkVector4 linear(cmd.linearVelocity.x * flightPub,
					cmd.linearVelocity.y * flightPub,
					cmd.linearVelocity.z * flightPub, 0);
				//the powered righting servo: angular velocity along up x worldUp
				//rights pitch and roll toward vertical, the planner condemns any
				//route while tilt breaches its envelope so this must hold it small
				const float* xf = (const float*)((UInt8*)rigid + 0xF0);
				float upx = xf[8], upy = xf[9], upz = xf[10];
				float wx = 5.0f * upy, wy = -5.0f * upx;
				float wl = sqrtf(wx * wx + wy * wy);
				if (wl > 1.5f) {
					wx *= 1.5f / wl;
					wy *= 1.5f / wl;
				}
				hkVector4 angular(wx, wy, bodyYawRate, 0);
				//dev diagnostic: the gap between what was
				//published and what the body kept names the brake
				static UInt32 s_flightApplyDiag = 0;
				if (++s_flightApplyDiag >= 75) {
					s_flightApplyDiag = 0;
					const float* lv = (const float*)((UInt8*)rigid + 0x1B0);
					float tilt = acosf(upz > 1.0f ? 1.0f : (upz < -1.0f ? -1.0f : upz));
					Log("flight apply: meas %.2f/%.2f/%.2f pub %.2f/%.2f/%.2f yaw %.2f cap %.1f mode %u "
						"tilt %.3f plan %u ladder %u safeU %u",
						lv[0] / flightPub, lv[1] / flightPub, lv[2] / flightPub,
						cmd.linearVelocity.x, cmd.linearVelocity.y,
						cmd.linearVelocity.z, bodyYawRate, cmd.speedCap,
						(UInt32)cmd.mode, tilt,
						s_cur->flight.plan.valid ? 1u : 0u,
						s_cur->flight.ladderExhausted ? 1u : 0u,
						s_cur->flight.safetyUnproven ? 1u : 0u);
				}
				rigid->motion.SetLinearVelocity(&linear);
				rigid->motion.SetAngularVelocity(&angular);
				s_cur->planarMotion.fvWX = cmd.linearVelocity.x;
				s_cur->planarMotion.fvWY = cmd.linearVelocity.y;
				s_fVertVel = cmd.linearVelocity.z;
				s_hkPrevVzRaw = linear.z;
				s_fSpeedAlpha = headingRate;
			}
			s_hkPrevCmdValid = false;
			s_hkPrevVzValid = true;
			s_hkImpulsedThisFrame = true;
			//the char controller phantom is the engine's position authority for an
			//actor, and this path moves only the rigid body, leaving the phantom
			//resting wherever the flight began until an engine sync snaps the ref
			//back to it. the follow path pays this warp inside TeleportActor every
			//frame, this path pays it here
			if (actor)
				if (UInt8* fcc = GetCharCtrl(actor))
					((void(__thiscall*)(UInt8*, const NiVector3*))0x5620E0)(
						fcc, &veh->position);
			HkBisectSample("prep-out", veh);
		}
		s_hkPoseHandoff = false;
		if (contactTelemetry) {
			const bool supportRide = SupportRide::Enabled();
			if (supportRide) {
				const auto* rigid = (const hkpRigidBody*)body;
				SupportContactDiagnostics::Bind(veh, s_hkProxyID, (hkpRigidBody*)body,
					DrivablesFrame(), (UInt32(rigid->group) << 16) | LAYER_LINEOFSIGHT);
			} else SupportContactDiagnostics::Reset();
			if (!s_aiDriving && !s_cur->flightAuthority)
				SupportMeshWelding::Bind((hkpRigidBody*)body, s_cfg, supportRide);
		}
		return true;
	}

	static void HkAxles(float& front, float& rear, float& half)
	{
		front = s_cfg.dynamicsFrontDistance > 0.5f ? s_cfg.dynamicsFrontDistance : 120.0f;
		rear = s_cfg.dynamicsRearDistance > 0.5f ? s_cfg.dynamicsRearDistance : 90.0f;
		half = s_cfg.dynamicsHalfTrack > 0.5f ? s_cfg.dynamicsHalfTrack
											  : (s_cfg.probeHalfWidth > 0.5f ? s_cfg.probeHalfWidth : 4.0f);
	}

	//judged against the ground under the wheels, a steep banked deck still stands on them
	static bool HkOffWheels()
	{
		constexpr float kRolledUp = 0.55f;
		if (SupportRide::Enabled()) return !SupportRide::Engaged();
		float front, rear, half, normal[3];
		HkAxles(front, rear, half);
		if (!s_hkRoot || !TravelStop::GroundNormal(front, rear, half, normal))
			return s_hkFrame.upDot < kRolledUp;
		const float* m = &s_hkRoot->m_transformWorld.rotate.cr[0][0];
		return m[2] * normal[0] + m[5] * normal[1] + m[8] * normal[2] < kRolledUp;
	}

	//forward speed the body lost between the last drive command and this frame's readback
	float HkDriveDrain(float seedFwd, float seedLeft)
	{
		if (!HkActive() || !s_hkPrevCmdValid || HkOffWheels() || DeckSlopeRuntime::AirHeld()) return 0;
		const HavokBody::Frame& hf = s_hkFrame;
		float dx = s_hkPrevCmdWX - (hf.fwdX * seedFwd + hf.leftX * seedLeft);
		float dy = s_hkPrevCmdWY - (hf.fwdY * seedFwd + hf.leftY * seedLeft);
		return hf.fwdX * dx + hf.fwdY * dy;
	}

	void HkApplyDriveDeltas(float newFwd, float newLeft, float newYaw,
		float seedFwd, float seedLeft, float seedYaw, float headingDelta)
	{
		//a rolled body tumbles freely, and a command it never took is no base for the next drain
		if (!HkActive() || HkOffWheels() || DeckSlopeRuntime::AirHeld()) {
			s_hkPrevCmdValid = false;
			return;
		}
		hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		float massInv = body->motion.bodyMassInv;
		if (massInv <= 0) return;
		SupportEnergyDiagnostics::Observe(SupportEnergyDiagnostics::kOther);
		TrackedRollTrace::StageScope rollTraceDrive(TrackedRollDiagnostic::kDrive);
		//the solver reports its velocity in the heading it just advanced to, the seed is in
		//the heading the frame started at. rotate back before differencing or the heading
		//change reads as a velocity change of size forward*yawRate, and since it always
		//opposes the turn it cancels about half the cornering force at speed
		float chd = cosf(headingDelta), shd = sinf(headingDelta);
		float cmdFwd = newFwd * chd - newLeft * shd;
		float cmdLeft = newFwd * shd + newLeft * chd;
		s_hkDvAccum += cmdFwd - seedFwd;
		s_hkDvLatAccum += cmdLeft - seedLeft;
		s_hkDYawAccum += newYaw - seedYaw;
		//what the body lost between last frame's command and this frame's readback.
		//held in world axes because the body rotates between the two samples, and in a
		//corner that heading change is the same size as the loss being measured. it is
		//resolved back into the current body axes only for reporting
		const HavokBody::Frame& hf = s_hkFrame;
		float seedWX = hf.fwdX * seedFwd + hf.leftX * seedLeft;
		float seedWY = hf.fwdY * seedFwd + hf.leftY * seedLeft;
		if (s_hkPrevCmdValid) {
			float dx = s_hkPrevCmdWX - seedWX, dy = s_hkPrevCmdWY - seedWY;
			s_hkDrainAccum += hf.fwdX * dx + hf.fwdY * dy;
			s_hkDrainLatAccum += hf.leftX * dx + hf.leftY * dy;
			s_hkDrainYawAccum += s_hkPrevCmdYaw - seedYaw;
		}
		s_hkPrevCmdWX = hf.fwdX * cmdFwd + hf.leftX * cmdLeft;
		s_hkPrevCmdWY = hf.fwdY * cmdFwd + hf.leftY * cmdLeft;
		s_hkPrevCmdYaw = newYaw;
		s_hkPrevCmdValid = true;
		float dF = cmdFwd - seedFwd, dL = cmdLeft - seedLeft;
		float dYaw = newYaw - seedYaw;
		float tangent[3], twist[3];
		if (SupportRide::TangentDrive(dF, dL, dYaw, tangent, twist)) {
			if (HavokBody::HasPlanarVelocityDelta(dF, dL)) {
				float scale = HavokBody::kMetresToGame * HavokBody::kVelScale / massInv * s_hkImpScale;
				__declspec(align(16)) float v[4] = {
					tangent[0] * scale, tangent[1] * scale, tangent[2] * scale, 0};
				ThisCall<void>(kFunc_ApplyLinearImpulse, s_hkWorldObj, &v);
				s_hkImpulsedThisFrame = true;
			}
			if (HavokBody::HasAngularVelocityDelta(dYaw)) {
				__declspec(align(16)) float a[4] = {twist[0], twist[1], twist[2], 0};
				ThisCall<void>(kFunc_ApplyAngularImpulse, s_hkWorldObj, &a);
			}
			SupportEnergyDiagnostics::Observe(SupportEnergyDiagnostics::kDrive);
			return;
		}
		if (HavokBody::HasPlanarVelocityDelta(dF, dL)) {
			float imp[3];
			HavokBody::DeltaToImpulse(s_hkFrame, dF, dL, 1.0f / massInv, imp);
			__declspec(align(16)) float v[4] = {
				imp[0] * s_hkImpScale, imp[1] * s_hkImpScale, 0, 0};
			ThisCall<void>(kFunc_ApplyLinearImpulse, s_hkWorldObj, &v);
			s_hkImpulsedThisFrame = true;
		}
		float invIz = ((float*)(s_hkBody + 0x1A0))[2];
		if (invIz > 1e-12f && HavokBody::HasAngularVelocityDelta(dYaw)) {
			__declspec(align(16)) float a[4] = {0, 0, dYaw / invIz, 0};
			ThisCall<void>(kFunc_ApplyAngularImpulse, s_hkWorldObj, &a);
		}
		SupportEnergyDiagnostics::Observe(SupportEnergyDiagnostics::kDrive);
	}

	bool HkSetVerticalVelocity(float metresPerSecond)
	{
		if (!HkActive() || metresPerSecond <= 0) return false;
		hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		hkVector4 velocity = body->motion.linVelocity;
		velocity.z = metresPerSecond * kHavokPerGameVel * 70.0f * s_hkImpScale;
		body->motion.SetLinearVelocity(&velocity);
		s_fVertVel = metresPerSecond;
		s_hkPrevVzRaw = velocity.z;
		s_hkPrevVzValid = true;
		s_hkImpulsedThisFrame = true;
		return true;
	}

	void HkApplySpeedChange(UInt8* worldObject, float massInv, float x, float y, float z)
	{
		if (!worldObject || !std::isfinite(massInv) || massInv <= 0) return;
		float k = kHavokPerGameVel * 70.0f * s_hkImpScale / massInv;
		__declspec(align(16)) float v[4] = {x * k, y * k, z * k, 0};
		ThisCall<void>(kFunc_ApplyLinearImpulse, worldObject, &v);
		if (s_cur && worldObject == s_hkWorldObj) s_hkImpulsedThisFrame = true;
	}

	//a launch is written times the impulse scale and falls at the measured gravity, both start at their nominals
	float HkFallGravity() { return s_hkGravMeasured / s_hkImpScale; }

	void HkAirGravity(float dt)
	{
		float share = s_cfg.airGravity;
		if (!(share >= 0.25f && share <= 4.0f) || share == 1.0f || !(dt > 0 && dt < 0.1f) || s_cur->passiveMotion
			|| !SupportRide::Clear())
			return;
		hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		hkVector4 velocity = body->motion.linVelocity;
		velocity.z -= (share - 1.0f) * s_hkGravMeasured * kHavokPerGameVel * 70.0f * dt;
		body->motion.SetLinearVelocity(&velocity);
		s_hkPrevVzRaw = velocity.z;
		s_hkImpulsedThisFrame = true;
	}

	void HkStabilizeRiddenHopper(float dt)
	{
		if (!s_cfg.hopper || !HkActive() || s_cur->passiveMotion
			|| s_cur->flightAuthority || !s_hkRoot)
			return;
		hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		//the engine runs rigid bodies at about twice real gravity, the hopper gives part of it back each frame
		if (s_cfg.hopGravityScale > 0 && s_cfg.hopGravityScale < 1.0f && dt > 0 && dt < 0.1f) {
			hkVector4 velocity = body->motion.linVelocity;
			velocity.z += (1.0f - s_cfg.hopGravityScale) * s_hkGravMeasured * kHavokPerGameVel * 70.0f * dt;
			body->motion.SetLinearVelocity(&velocity);
			s_hkPrevVzRaw = velocity.z;
			s_hkImpulsedThisFrame = true;
		}
		const float* m = &s_hkRoot->m_transformWorld.rotate.cr[0][0];
		const hkVector4& current = body->motion.angVelocity;
		HopperDynamics::AngularMotion stabilized;
		if (!HopperDynamics::StabilizeAngular(m[2], m[5], m[8],
				current.x, current.y, current.z, stabilized))
			return;
		hkVector4 angular(stabilized.x, stabilized.y, stabilized.z, 0);
		body->motion.SetAngularVelocity(&angular);
	}

	void HkShiftMotorcycleAirWeight(float dt)
	{
		bool boostReleased = s_cur->motorcycleAirBoostReleased;
		s_cur->motorcycleAirBoostReleased = false;
		s_cur->motorcycleAirPitchInput = s_cur->motorcycleAirPitchDelta = 0;
		if (!s_cfg.motorcycle || s_cfg.hoverBike || !HkActive()
			|| s_cur != &s_playerSession || !s_driving || s_cur->passiveMotion
			|| s_aiDriving || s_mountPhase || !s_airborne || !s_landingGate.flight
			|| s_rollover || s_hkRollover.active || s_impactBailoutPending)
			return;
		for (int w = 0; w < 4; ++w)
			if (s_cur->springs.fWheelGnd[w] || !std::isfinite(s_cur->springs.fWheelSupport[w])
				|| s_cur->springs.fWheelSupport[w] > 0.01f) return;
		float command = RideControls::MotorcycleAirLean(boostReleased);
		s_cur->motorcycleAirBoostReleased = boostReleased;
		if (command == 0) return;
		hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		const auto& rotation = body->motion.motionState.transform.rotation;
		const auto& angular = body->motion.angVelocity;
		float left[3] = {rotation.cr[1][0], rotation.cr[1][1], rotation.cr[1][2]};
		float current[3] = {angular.x, angular.y, angular.z}, shifted[3];
		s_cur->motorcycleAirPitchInput = command;
		if (!MotorcycleAirControl::Shift(left, current, command, dt, shifted)) return;
		SupportEnergyDiagnostics::Observe(SupportEnergyDiagnostics::kOther);
		hkVector4 velocity(shifted[0], shifted[1], shifted[2], 0);
		body->motion.SetAngularVelocity(&velocity);
		SupportEnergyDiagnostics::Observe(SupportEnergyDiagnostics::kAssist);
		for (int i = 0; i < 3; ++i)
			s_cur->motorcycleAirPitchDelta += (shifted[i] - current[i]) * left[i];
	}

	//the rider keeps the hull upright against the surface the wheels stand on
	static void HkBalanceMotorcycle(float dt)
	{
		bool motorcycle = s_cfg.motorcycle && !s_cfg.hoverBike;
		bool singleTrack = SupportRide::SingleTrack() && SupportRide::Enabled();
		bool cycle = !motorcycle && singleTrack;
		bool flying = s_airborne && (EasyBikes::Active() || s_cur->motorcycleLanding.air);
		if ((!motorcycle && !cycle) || s_cur->passiveMotion
			|| (s_airborne && !flying) || s_rollover || s_hkRollover.active || s_jumpGrace > 0) return;
		if (cycle && ((!SupportRide::Touching() && !flying) || DeckSlopeRuntime::AirHeld() || DeckSlopeRuntime::Turning())) return;
		hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		const auto& a = body->motion.angVelocity;
		const auto& rotation = body->motion.motionState.transform.rotation;
		float balanceMatrix[9];
		for (unsigned r = 0; r < 3; ++r)
			for (unsigned c = 0; c < 3; ++c) balanceMatrix[r * 3 + c] = rotation.cr[c][r];
		float angular[3] = {a.x, a.y, a.z}, balanced[3];
		//the visual probes can miss the road while both rolling tyres carry the bike
		float support = flying ? 1.0f : singleTrack ? SupportRide::TouchingSupport()
													: (s_cur->springs.fWheelSupport[0] + s_cur->springs.fWheelSupport[1] + s_cur->springs.fWheelSupport[2] + s_cur->springs.fWheelSupport[3]) * 0.25f;
		NiVector3 surface;
		SupportRide::QueryUp(surface);
		float up[3] = {surface.x, surface.y, surface.z};
		float strength = 1;
		//at strength 1 the single-track tipping torque beats the upright hold on level ground
		UInt32 preset = EasyBikes::Preset(s_cfg);
		if ((flying || (SupportRide::Engaged() && surface.z > 0.9f))
			&& (motorcycle || preset != DrivingDynamics::kHandlingSim))
			strength = preset == DrivingDynamics::kHandlingArcade ? 2.5f : 2.0f;
		bool changed = HavokBody::MotorcycleBalance(balanceMatrix, angular, support, dt, up, balanced, strength);
		if (!changed)
			for (int i = 0; i < 3; ++i) balanced[i] = angular[i];
		float forward[3] = {balanceMatrix[0], balanceMatrix[3], balanceMatrix[6]}, left[3] = {balanceMatrix[1], balanceMatrix[4], balanceMatrix[7]};
		float hullUp[3] = {balanceMatrix[2], balanceMatrix[5], balanceMatrix[8]}, held[3];
		if (EasyBikes::Active()
			&& EasyRoads::Upright(up, forward, left, hullUp, balanced, flying ? 1.0f : SupportFrameCore::LevelBlend(surface.z), held)) {
			for (int i = 0; i < 3; ++i) balanced[i] = held[i];
			changed = true;
		}
		if (changed) {
			hkVector4 velocity(balanced[0], balanced[1], balanced[2], 0);
			body->motion.SetAngularVelocity(&velocity);
		}
	}

	static bool HkRecoverSunk(TESObjectREFR* veh, float bodyZ, float dt)
	{
		GroundEvidence::Sample ground = GroundEvidence::Read(s_cur->springs.fGndZ, s_fPhHit);
		GroundEvidence::Recovery action = GroundEvidence::AdvanceRecovery(
			s_hkSunkTime, ground, bodyZ, dt, s_cfg.oneBody);
		if (action == GroundEvidence::kReportOneBody) {
			if (s_cur->hkGroundRejectLogs < GroundEvidence::kReportLimit) {
				++s_cur->hkGroundRejectLogs;
				Log("hk ground guard: ref %08X below four current hits by %.1f, onebody reset withheld; manual recovery remains available",
					veh->refID, ground.lowest - bodyZ);
			}
		} else if (action == GroundEvidence::kRespawnActorProxy) {
			Log("hk: body tunneled %.0f under four current ground hits, respawning actor proxy",
				ground.lowest - bodyZ);
			HkDespawnProxy();
			HkSpawnProxy(veh, false);
			return true;
		}
		return false;
	}

	static void ForgetSpringRates()
	{
		for (int w = 0; w < 4; w++) {
			s_hkLenRest[w] = -1000.0f;
			s_hkDuSmooth[w] = 0;
			s_hkBumpDepthPrev[w] = 0;
			s_hkBumpRate[w] = 0;
			s_hkBumpDepthValid[w] = false;
		}
	}

	void HkForgetRates()
	{
		ForgetSpringRates();
		s_hkPrevVzValid = false;
		s_hkPrevCmdValid = false;
		SupportRide::ForgetRates();
	}

	void HkApplySuspension(TESObjectREFR* veh, float dt)
	{
		//solid tyre shapes carry the body and the partner reaction in havok
		if (s_cfg.nativeTyreCollision) {
			s_hkSunkTime = 0;
			for (int w = 0; w < 4; w++) s_hkSuspN[w] = 0;
			return;
		}
		bool bumpWasEnabled = s_hkBumpFrame.enabled;
		bool coupledWasEnabled = s_hkBumpFrame.coupled;
		bool bumpEnabled = UsesSuspensionBumpStop(s_cfg);
		bool coupledEnabled = UsesSuspensionCoupledBody(s_cfg);
		bool wrenchEnabled = UsesSuspensionContactAuthority(s_cfg);
		s_hkBumpFrame = HavokBody::SuspensionBumpFrame();
		s_hkBumpFrame.enabled = bumpEnabled;
		s_hkBumpFrame.coupled = coupledEnabled;
		if (bumpWasEnabled != bumpEnabled || coupledWasEnabled != coupledEnabled) ForgetSpringRates();
		if (SupportRide::Enabled()) {
			if (SupportRide::OffLevel()) s_hkSunkTime = 0;
			else if (HkRecoverSunk(veh, s_hkRef->position.z, dt)) return;
			float front, rear, half;
			HkAxles(front, rear, half);
			SupportRide::Apply(veh, dt, front, rear, half);
			HkBalanceMotorcycle(dt);
			SupportEnergyDiagnostics::Observe(SupportEnergyDiagnostics::kAssist);
			return;
		}
		if (!HkActive() || s_cur->flightAuthority || !std::isfinite(dt) || dt <= 0
			|| HkOffWheels()) {
			s_hkSunkTime = 0;
			for (int w = 0; w < 4; w++) {
				s_hkSuspN[w] = 0;
				s_hkBumpDepthPrev[w] = 0;
				s_hkBumpRate[w] = 0;
				s_hkBumpDepthValid[w] = false;
			}
			return;
		}
		float massInv = *(float*)(s_hkBody + 0x1AC);
		if (massInv <= 0) {
			s_hkSunkTime = 0;
			return;
		}
		s_hkBumpFrame.wrenchEnabled = wrenchEnabled;
		float mass = 1.0f / massInv;
		const float* m = &s_hkRoot->m_transformWorld.rotate.cr[0][0];
		float front, rear, half;
		HkAxles(front, rear, half);
		//real newton springs from the authored ride frequency and static corner masses, the
		//legacy s_cur->springs.fSuspF stiffness values are frontier units and only feed the tyre load model.
		//gravity preload makes the rest sum m g and the equilibrium sit at the authored length
		float freq = s_cfg.rideFrequencyHz > 0.05f ? s_cfg.rideFrequencyHz : 1.8f;
		float zeta = s_cfg.rideDampingRatio > 0.05f ? s_cfg.rideDampingRatio : 0.30f;
		//static weight split about the real centre of mass, an origin-based split leaves a
		//permanent pitch moment the springs absorb by sagging one end (the 736 rode low)
		float mFront = RestingSuspension::CornerMass(mass, front, rear, s_hkComX,
			s_cfg.hkPitchTrim, true);
		float mRear = RestingSuspension::CornerMass(mass, front, rear, s_hkComX,
			s_cfg.hkPitchTrim, false);
		float omega = 6.2831853f * freq;
		float capHi = s_cfg.hkSuspCapG > 0.5f ? s_cfg.hkSuspCapG : 4.0f;
		float capLo = capHi < 2.2f ? capHi : 2.2f;
		float capG = Remap(fabsf(s_cur->planarMotion.speed), 150.0f, 1000.0f, capLo, capHi);
		float totalZ = 0, tx = 0, ty = 0;
		float requestedForce[4] = {};
		float requestedCoupledBump[4] = {};
		float cornerMass[4] = {};
		float leverX[4] = {}, leverY[4] = {};
		float bodyZ = s_hkRef->position.z;
		HavokBody::CoupledBodyTargetResult coupledTarget;
		bool contactAuthority = UsesSuspensionContactAuthority(s_cfg)
			&& s_cur->springs.suspensionAuthorityValid;
		bool coupledSupport = false;
		if (coupledEnabled && contactAuthority) {
			HavokBody::CoupledBodyTargetInput targetInput;
			float scaleX = front > rear ? front : rear;
			float frontHalf = SuspensionContactShadow::AxleHalfTrack(0, half,
				s_cfg.suspensionHalfTrackF, s_cfg.suspensionHalfTrackR);
			float rearHalf = SuspensionContactShadow::AxleHalfTrack(2, half,
				s_cfg.suspensionHalfTrackF, s_cfg.suspensionHalfTrackR);
			float scaleY = frontHalf > rearHalf ? frontHalf : rearHalf;
			if (scaleX < 1.0f) scaleX = 1.0f;
			if (scaleY < 1.0f) scaleY = 1.0f;
			for (int w = 0; w < 4; w++) {
				float restLength = w < 2 ? s_cfg.restLenF : s_cfg.restLenR;
				targetInput.rawCompression[w] = restLength
					- s_cur->springs.suspensionAuthorityRawLength[w];
				targetInput.targetCompression[w] = w < 2
					? s_cfg.wheelBumpStartF
					: s_cfg.wheelBumpStartR;
				targetInput.droop[w] = w < 2
					? s_cfg.wheelTravelDownF
					: s_cfg.wheelTravelDownR;
				targetInput.bodyTravelGain[w] = s_cur->springs.suspensionAuthorityBodyGain[w];
				s_hkBumpFrame.bodyTravelGain[w] = targetInput.bodyTravelGain[w];
				float ax = w < 2 ? front : -rear;
				float axleHalf = SuspensionContactShadow::AxleHalfTrack(w, half,
					s_cfg.suspensionHalfTrackF, s_cfg.suspensionHalfTrackR);
				float ay = (w & 1) ? -axleHalf : axleHalf;
				targetInput.planeX[w] = ax / scaleX;
				targetInput.planeY[w] = ay / scaleY;
				s_hkBumpFrame.compression[w] = targetInput.rawCompression[w];
				s_hkBumpFrame.rawDepth[w] = targetInput.rawCompression[w]
					- targetInput.targetCompression[w];
				if (s_hkBumpFrame.rawDepth[w] < 0)
					s_hkBumpFrame.rawDepth[w] = 0;
			}
			coupledTarget = HavokBody::SolveCoupledBodyTarget(targetInput);
			if (coupledTarget.active && !coupledTarget.feasible) {
				for (int w = 0; w < 4; w++)
					targetInput.targetCompression[w] = w < 2
						? s_cfg.wheelTravelUpF
						: s_cfg.wheelTravelUpR;
				coupledTarget = HavokBody::SolveCoupledBodyTarget(targetInput);
				s_hkBumpFrame.coupledHardTarget = true;
			}
			coupledSupport = HavokBody::CoupledBodyForceEligible(coupledTarget,
				s_cur->springs.fWheelSupport);
			s_hkBumpFrame.coupledValid = coupledTarget.valid;
			s_hkBumpFrame.coupledFeasible = coupledTarget.feasible;
			s_hkBumpFrame.coupledHeave = coupledTarget.heave;
			s_hkBumpFrame.coupledPitch = coupledTarget.pitch;
			s_hkBumpFrame.coupledRoll = coupledTarget.roll;
			for (int w = 0; w < 4; w++)
				s_hkBumpFrame.coupledCorner[w] = coupledTarget.corner[w];
			s_hkBumpFrame.coupledWithheld = coupledTarget.active && !coupledSupport;
		}
		if (HkRecoverSunk(veh, bodyZ, dt)) return;
		for (int w = 0; w < 4; w++) {
			float support = s_cur->springs.fWheelSupport[w];
			if (support <= 0.0001f) {
				s_hkSuspN[w] = 0;
				s_hkDuSmooth[w] = 0;
				s_hkLenRest[w] = -1000.0f;
				s_hkBumpDepthPrev[w] = 0;
				s_hkBumpRate[w] = 0;
				s_hkBumpDepthValid[w] = false;
				continue;
			}
			float mCorner = w < 2 ? mFront : mRear;
			cornerMass[w] = mCorner;
			float ax = w < 2 ? front : -rear;
			float axleHalf = SuspensionContactShadow::AxleHalfTrack(w, half,
				s_cfg.suspensionHalfTrackF, s_cfg.suspensionHalfTrackR);
			float ay = (w & 1) ? -axleHalf : axleHalf;
			//attitude-aware compression: how far the body's own corner plane sits below the
			//ground at this wheel. the legacy flat-anchor plane measure reads the same length
			//at any body pitch, which left the suspension with zero attitude stiffness and
			//the body riding gravity-level down every slope, tail in the air
			float cornerZ = bodyZ + m[6] * ax + m[7] * ay;
			float restLength = w < 2 ? s_cfg.restLenF : s_cfg.restLenR;
			float rawU = contactAuthority
				? (restLength - s_cur->springs.suspensionAuthorityRawLength[w]) / 70.0f
				: (s_cur->springs.fGndZ[w] - cornerZ) / 70.0f;
			float u = contactAuthority
				? (restLength - s_cur->springs.suspensionAuthorityLength[w]) / 70.0f
				: (s_cur->springs.fGndZ[w] - cornerZ) / 70.0f;
			float physicalCompression = w < 2
				? s_cfg.springCompressionF
				: s_cfg.springCompressionR;
			if (contactAuthority) {
				float droop = w < 2 ? s_cfg.springDroopF : s_cfg.springDroopR;
				float compressionM = physicalCompression / 70.0f;
				float droopM = droop / 70.0f;
				if (compressionM < 0.05f) compressionM = 0.05f;
				if (droopM < 0.05f) droopM = 0.05f;
				if (u > compressionM) u = compressionM;
				else if (u < -droopM) u = -droopM;
			} else {
				float travelM = (w < 2 ? s_cfg.travelF : s_cfg.travelR) / 70.0f;
				if (travelM < 0.05f) travelM = 0.05f;
				if (u > travelM) u = travelM;
				else if (u < -travelM * 2.0f) u = -travelM * 2.0f;
			}
			float springU = u;
			HavokBody::BumpStopResult bump;
			if (bumpEnabled && contactAuthority) {
				float visualCompression = w < 2
					? s_cfg.wheelBumpStartF
					: s_cfg.wheelBumpStartR;
				float rawCompression = rawU * 70.0f;
				float rawDepth = rawCompression - visualCompression;
				if (rawDepth < 0) rawDepth = 0;
				float coupledDepth = coupledEnabled && coupledTarget.feasible
					? coupledTarget.corner[w]
					: 0;
				if (coupledDepth < 0) coupledDepth = 0;
				float depthM = (coupledEnabled ? coupledDepth : rawDepth) / 70.0f;
				if (depthM < 0) depthM = 0;
				bool forceEligible = !coupledEnabled
					|| (coupledTarget.active && coupledTarget.feasible && coupledSupport);
				float bumpRate = forceEligible && s_hkBumpDepthValid[w] && dt > 0.001f
					? (depthM - s_hkBumpDepthPrev[w]) / dt
					: 0;
				if (bumpRate > 3.0f) bumpRate = 3.0f;
				else if (bumpRate < -3.0f) bumpRate = -3.0f;
				if (forceEligible) {
					s_hkBumpDepthPrev[w] = depthM;
					s_hkBumpDepthValid[w] = true;
					s_hkBumpRate[w] += (bumpRate - s_hkBumpRate[w])
						* (dt / (dt + 0.04f));
				} else {
					s_hkBumpDepthPrev[w] = 0;
					s_hkBumpDepthValid[w] = false;
					s_hkBumpRate[w] = 0;
				}
				HavokBody::BumpStopInput bumpInput;
				bumpInput.compression = coupledEnabled ? coupledDepth : rawCompression;
				bumpInput.visualCompression = coupledEnabled ? 0 : visualCompression;
				bumpInput.physicalCompression = coupledEnabled
					? (s_cur->springs.suspensionAuthorityBodyGain[w] > 0.001f
							  ? (physicalCompression - visualCompression)
								  / s_cur->springs.suspensionAuthorityBodyGain[w]
							  : 0)
					: physicalCompression;
				bumpInput.compressionRate = s_hkBumpRate[w];
				bumpInput.cornerMass = mCorner;
				bumpInput.angularFrequency = omega;
				bumpInput.dampingRatio = zeta;
				bumpInput.support = forceEligible ? support : 0;
				if (forceEligible) bump = HavokBody::SolveBumpStop(bumpInput);
				s_hkBumpFrame.compression[w] = rawCompression;
				s_hkBumpFrame.rawDepth[w] = rawDepth;
				s_hkBumpFrame.depth[w] = bump.depth;
				s_hkBumpFrame.rate[w] = s_hkBumpRate[w];
				s_hkBumpFrame.springForce[w] = bump.springForce;
				s_hkBumpFrame.dampingForce[w] = bump.dampingForce;
				s_hkBumpFrame.requestedBumpForce[w] = bump.force;
				requestedCoupledBump[w] = coupledEnabled ? bump.force : 0;
			} else {
				s_hkBumpDepthPrev[w] = 0;
				s_hkBumpRate[w] = 0;
				s_hkBumpDepthValid[w] = false;
			}
			//compression rate as the gap's own derivative, ground relative by construction,
			//smoothed so single frame spikes cannot pump
			float prev = s_hkLenRest[w];
			float rate = prev > -900.0f && dt > 0.001f ? (springU - prev) / dt : 0;
			if (rate > 3.0f) rate = 3.0f;
			else if (rate < -3.0f) rate = -3.0f;
			s_hkLenRest[w] = springU;
			s_hkDuSmooth[w] += (rate - s_hkDuSmooth[w]) * (dt / (dt + 0.04f));
			float du = s_hkDuSmooth[w];
			HavokBody::SuspensionCornerForceInput springInput;
			springInput.compressionM = springU;
			springInput.compressionRate = du;
			springInput.cornerMass = mCorner;
			springInput.angularFrequency = omega;
			springInput.dampingRatio = zeta;
			springInput.support = support;
			springInput.bumpForce = coupledEnabled ? 0 : bump.force;
			HavokBody::SuspensionCornerForceResult spring =
				HavokBody::SolveSuspensionCornerForce(springInput);
			s_hkSuspN[w] = spring.valid ? spring.force : 0;
			requestedForce[w] = s_hkSuspN[w];
			HavokBody::LeverWorld(m, ax - s_hkComX, ay - s_hkComY,
				&leverX[w], &leverY[w]);
		}
		if (coupledEnabled && coupledTarget.active && coupledTarget.feasible
			&& coupledSupport) {
			float bumpTotal = 0, positiveTravel = 0;
			for (int w = 0; w < 4; w++) {
				bumpTotal += requestedCoupledBump[w];
				if (coupledTarget.corner[w] > 0)
					positiveTravel += coupledTarget.corner[w] * 0.25f;
			}
			HavokBody::CoupledBumpRiseInput riseInput;
			riseInput.requestedForce = bumpTotal;
			riseInput.positiveCornerTravel = positiveTravel;
			riseInput.bodyMass = mass;
			riseInput.currentVerticalSpeed = s_fVertVel;
			riseInput.angularFrequency = omega;
			riseInput.deltaTime = dt;
			riseInput.maximumRiseSpeed = s_cfg.hkGroundKickMaxUpSpeed * 0.5f;
			if (riseInput.maximumRiseSpeed < 0.5f) riseInput.maximumRiseSpeed = 0.5f;
			else if (riseInput.maximumRiseSpeed > 1.25f)
				riseInput.maximumRiseSpeed = 1.25f;
			riseInput.maximumAcceleration = capG * 9.81f * 0.5f;
			HavokBody::CoupledBumpRiseResult rise =
				HavokBody::LimitCoupledBumpRise(riseInput);
			if (rise.valid) {
				s_hkBumpFrame.riseLimited = rise.limited;
				s_hkBumpFrame.coupledRiseScale = rise.scale;
				s_hkBumpFrame.coupledRiseTarget = rise.targetSpeed;
				s_hkBumpFrame.coupledRiseDelta = rise.requestedDelta;
				for (int w = 0; w < 4; w++) {
					requestedCoupledBump[w] *= rise.scale;
					requestedForce[w] += requestedCoupledBump[w];
					s_hkSuspN[w] = requestedForce[w];
				}
			} else s_hkBumpFrame.coupledWithheld = true;
		}
		if (wrenchEnabled) {
			HavokBody::SuspensionForceInput forceInput;
			forceInput.bodyMass = mass;
			forceInput.capG = capG;
			float impulseScale = dt * HavokBody::kMetresToGame
				* HavokBody::kVelScale * s_hkImpScale;
			forceInput.limitAngularResponse = true;
			forceInput.angularImpulseScale = impulseScale;
			forceInput.leverScale = s_cfg.hkLeverScale;
			forceInput.deltaTime = dt;
			constexpr float degreesToRadians = 0.0174532925f;
			forceInput.maximumAngularAcceleration =
				s_cfg.hkSuspAngularAccel * degreesToRadians;
			forceInput.maximumAngularSpeed = s_cfg.hkSuspAngularSpeed * degreesToRadians;
			forceInput.preserveHeave = coupledEnabled;
			hkpRigidBody* rigid = (hkpRigidBody*)s_hkBody;
			if (rigid->motion.type == hkpMotion::kMotionType_Sphere
				|| rigid->motion.type == hkpMotion::kMotionType_Box) {
				__declspec(align(16)) hkMatrix3x4 inverseInertia;
				rigid->motion.GetInertiaInvWorld(&inverseInertia);
				forceInput.inverseInertia[0] = inverseInertia.cr[0][0];
				forceInput.inverseInertia[1] = inverseInertia.cr[1][0];
				forceInput.inverseInertia[2] = inverseInertia.cr[2][0];
				forceInput.inverseInertia[3] = inverseInertia.cr[0][1];
				forceInput.inverseInertia[4] = inverseInertia.cr[1][1];
				forceInput.inverseInertia[5] = inverseInertia.cr[2][1];
				forceInput.inverseInertia[6] = inverseInertia.cr[0][2];
				forceInput.inverseInertia[7] = inverseInertia.cr[1][2];
				forceInput.inverseInertia[8] = inverseInertia.cr[2][2];
			} else forceInput.angularImpulseScale = 0;
			forceInput.angularVelocity[0] = rigid->motion.angVelocity.x;
			forceInput.angularVelocity[1] = rigid->motion.angVelocity.y;
			forceInput.angularVelocity[2] = rigid->motion.angVelocity.z;
			forceInput.forward[0] = m[0];
			forceInput.forward[1] = m[3];
			forceInput.forward[2] = m[6];
			forceInput.left[0] = m[1];
			forceInput.left[1] = m[4];
			forceInput.left[2] = m[7];
			for (int w = 0; w < 4; w++) {
				forceInput.force[w] = requestedForce[w];
				forceInput.cornerMass[w] = cornerMass[w] > 0
					? cornerMass[w]
					: (w < 2 ? mFront : mRear);
				forceInput.leverX[w] = leverX[w];
				forceInput.leverY[w] = leverY[w];
				forceInput.support[w] = s_cur->springs.fWheelSupport[w];
			}
			HavokBody::SuspensionForceResult bounded =
				HavokBody::BoundSuspensionForces(forceInput);
			s_hkBumpFrame.wrenchValid = bounded.valid;
			if (bounded.valid) {
				totalZ = bounded.totalForce * impulseScale;
				tx = bounded.torqueX * impulseScale;
				ty = bounded.torqueY * impulseScale;
				s_hkBumpFrame.cornerLimited = bounded.cornerLimited;
				s_hkBumpFrame.bodyLimited = bounded.bodyLimited;
				s_hkBumpFrame.angularLimited = bounded.angularLimited;
				s_hkBumpFrame.heavePreserved = bounded.heavePreserved;
				s_hkBumpFrame.totalForce = bounded.totalForce;
				s_hkBumpFrame.forceLimit = bounded.bodyLimit;
				s_hkBumpFrame.bodyScale = bounded.bodyScale;
				s_hkBumpFrame.angularScale = bounded.angularScale;
				s_hkBumpFrame.requestedTorqueX = bounded.requestedTorqueX;
				s_hkBumpFrame.requestedTorqueY = bounded.requestedTorqueY;
				s_hkBumpFrame.appliedTorqueX = bounded.torqueX;
				s_hkBumpFrame.appliedTorqueY = bounded.torqueY;
				s_hkBumpFrame.currentAngularSpeed = sqrtf(
					bounded.currentRollRate * bounded.currentRollRate
					+ bounded.currentPitchRate * bounded.currentPitchRate);
				s_hkBumpFrame.requestedAngularDelta = bounded.requestedAngularDelta;
				s_hkBumpFrame.appliedAngularDelta = bounded.appliedAngularDelta;
				s_hkBumpFrame.predictedAngularSpeed = sqrtf(
					bounded.predictedRollRate * bounded.predictedRollRate
					+ bounded.predictedPitchRate * bounded.predictedPitchRate);
				s_hkBumpFrame.angularAccelerationLimit =
					forceInput.maximumAngularAcceleration;
				s_hkBumpFrame.angularSpeedLimit = forceInput.maximumAngularSpeed;
				float coupledBumpTotal = 0;
				if (coupledEnabled)
					for (int w = 0; w < 4; w++)
						coupledBumpTotal += requestedCoupledBump[w];
				float appliedCoupledTotal = coupledBumpTotal * bounded.bodyScale;
				if (coupledEnabled && !bounded.heavePreserved)
					appliedCoupledTotal *= bounded.angularScale;
				if (appliedCoupledTotal > bounded.totalForce)
					appliedCoupledTotal = bounded.totalForce;
				for (int w = 0; w < 4; w++) {
					s_hkSuspN[w] = bounded.applied[w];
					s_hkBumpFrame.appliedForce[w] = bounded.applied[w];
					if (coupledEnabled) {
						s_hkBumpFrame.appliedBumpForce[w] = bounded.totalForce > 0
							? appliedCoupledTotal * bounded.applied[w]
								/ bounded.totalForce
							: 0;
					} else {
						float scale = requestedForce[w] > 0
							? bounded.applied[w] / requestedForce[w]
							: 0;
						s_hkBumpFrame.appliedBumpForce[w] =
							s_hkBumpFrame.requestedBumpForce[w] * scale;
					}
					s_hkBumpFrame.work[w] = s_hkBumpFrame.appliedBumpForce[w]
						* s_hkBumpFrame.rate[w] * dt;
				}
			} else {
				for (int w = 0; w < 4; w++) s_hkSuspN[w] = 0;
			}
		} else {
			for (int w = 0; w < 4; w++) {
				float imp = HavokBody::SuspensionImpulse(requestedForce[w], dt,
								cornerMass[w], capG)
					* s_hkImpScale;
				if (imp <= 0) continue;
				totalZ += imp;
				tx += leverY[w] * imp;
				ty -= leverX[w] * imp;
			}
		}
		if (totalZ > 0) s_hkImpulsedThisFrame = true;
		s_dbgSuspImpZ = totalZ;
		s_dbgSuspTx = tx;
		s_dbgSuspTy = ty;
		s_hkTelem -= dt;
		bool traceSuspension = s_hkTelem <= 0;
		if (traceSuspension) {
			s_hkTelem = 1.0f;
			GroundEvidence::Sample currentGround = GroundEvidence::Read(s_cur->springs.fGndZ, s_fPhHit);
			const bool cachedHits[4] = {true, true, true, true};
			GroundEvidence::Sample cachedGround = GroundEvidence::Read(s_cur->springs.fGndZ, cachedHits);
			if (currentGround.count < GroundEvidence::kWheels
				&& GroundEvidence::Sunk(cachedGround, bodyZ)
				&& s_cur->hkGroundRejectLogs < GroundEvidence::kReportLimit) {
				++s_cur->hkGroundRejectLogs;
				Log("airground: ref %08X coast %u hits %u%u%u%u cached %.1f current %.1f body %.1f riderPrev %.1f v %.2f/%.2f/%.2f recovery withheld",
					veh->refID, s_cur->passiveMotion ? 1u : 0u,
					s_fPhHit[0] ? 1u : 0u, s_fPhHit[1] ? 1u : 0u,
					s_fPhHit[2] ? 1u : 0u, s_fPhHit[3] ? 1u : 0u,
					cachedGround.lowest, currentGround.lowest, bodyZ,
					s_seatedRiderWorldValid ? s_seatedRiderWorld.z : GroundEvidence::kNoGround,
					s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY, s_fVertVel);
			}
			//name the surface the suspension stands on: an independent ray from high above
			//with the player's identity, plus who owns the hit and the wheel materials
			{
				PlayerCharacter* rpc = PlayerCharacter::GetSingleton();
				UInt32 rfi = 0;
				((UInt32 * (__thiscall*)(Actor*, UInt32*)) kAddr_GetActorFilterInfo)(rpc, &rfi);
				rfi = (rfi & 0xFFFF0000) | 37;
				float frac = 1.0f;
				UInt32 hitActor = 0;
				TESObjectREFR* owner = nullptr;
				int mat = -1;
				float top = veh->position.z + 500.0f;
				bool hit = ProbeRay(veh->position.x, veh->position.y, top,
					veh->position.x, veh->position.y, top - 1200.0f, rfi, &frac,
					&hitActor, &owner, &mat);
				Log("hkG: ref ray hit %d z %.1f owner %08X mat %d | wheel mats %d/%d/%d/%d gndProbe %.1f gndStep %.1f rejects %u",
					hit, hit ? top - frac * 1200.0f : 0,
					owner ? owner->refID : 0, mat,
					s_cur->wheelSurfaceRuntime.wheelMaterial[0], s_cur->wheelSurfaceRuntime.wheelMaterial[1], s_cur->wheelSurfaceRuntime.wheelMaterial[2], s_cur->wheelSurfaceRuntime.wheelMaterial[3],
					s_cur->springs.fGndZ[0], s_dbgGndStep, SceneQueries::RejectCount());
				Log("hkGA: rays %u hits %u accepted %u rejected self/actor/vehicle/above/invalid %u/%u/%u/%u/%u budget %u busy %u high %u",
					SceneQueries::Stats().rays, SceneQueries::Stats().hits,
					SceneQueries::Stats().accepted, SceneQueries::Stats().selfRejected,
					SceneQueries::Stats().actorRejected,
					SceneQueries::Stats().foreignVehicleRejected,
					SceneQueries::Stats().aboveAxleRejected,
					SceneQueries::Stats().invalid,
					SceneQueries::Stats().budget, SceneQueries::Stats().busy,
					SceneQueries::Stats().highWater);
				SceneQueries::ResetStats();
				s_dbgGndStep = 0;
			}
			if (!s_hkPoseLogged) {
				s_hkPoseLogged = true;
				HkLogPose("drive", veh);
			}
			Log("hkT: z %.1f vehZ %.1f gnd %.1f/%.1f/%.1f/%.1f up %.2f v %.1f/%.1f/%.2f m/s g %.1f scale %.2f",
				s_hkRef->position.z, veh->position.z,
				s_cur->springs.fGndZ[0], s_cur->springs.fGndZ[1], s_cur->springs.fGndZ[2], s_cur->springs.fGndZ[3], s_hkFrame.upDot,
				s_cur->planarMotion.fvWX, s_cur->planarMotion.fvWY, s_fVertVel, s_hkGravMeasured, s_hkImpScale);
			Log("hkW: N %.0f/%.0f/%.0f/%.0f u %.0f/%.0f/%.0f/%.0f sup %.1f/%.1f/%.1f/%.1f pitch %.1f roll %.1f",
				s_hkSuspN[0], s_hkSuspN[1], s_hkSuspN[2], s_hkSuspN[3],
				s_hkLenRest[0] > -900.0f ? s_hkLenRest[0] * 70.0f : 0,
				s_hkLenRest[1] > -900.0f ? s_hkLenRest[1] * 70.0f : 0,
				s_hkLenRest[2] > -900.0f ? s_hkLenRest[2] * 70.0f : 0,
				s_hkLenRest[3] > -900.0f ? s_hkLenRest[3] * 70.0f : 0,
				s_cur->springs.fWheelSupport[0], s_cur->springs.fWheelSupport[1], s_cur->springs.fWheelSupport[2], s_cur->springs.fWheelSupport[3],
				s_fPitchApply, s_fRollApply);
			Log("hkD: dv %.2f/%.2f dyaw %.2f drain %.2f/%.2f/%.3f speed %.0f/%.0f rpm %.0f gear %u util %.2f/%.2f",
				s_hkDvAccum, s_hkDvLatAccum, s_hkDYawAccum,
				s_hkDrainAccum, s_hkDrainLatAccum, s_hkDrainYawAccum,
				s_cur->planarMotion.speed, s_cfg.topSpeed, s_cur->drivetrain.rpm, s_cur->drivetrain.gear, s_cur->drivetrain.tireUseFront, s_cur->drivetrain.tireUseRear);
			UInt8* vroot = GetVehicleNode(veh);
			float rootZ = 0, leanZ = 0, chasZ = 0;
			if (vroot) {
				rootZ = ((NiAVObject*)vroot)->m_transformWorld.translate.z;
				UInt8* lean = SpliceNode(vroot, "Bip01", "##DrvLean");
				if (lean) {
					leanZ = ((NiAVObject*)lean)->m_transformWorld.translate.z;
					UInt8** kids = *(UInt8***)(lean + 0xA0);
					if (kids && kids[0])
						chasZ = ((NiAVObject*)kids[0])->m_transformWorld.translate.z;
				}
			}
			PlayerCharacter* tpc = PlayerCharacter::GetSingleton();
			Log("hkV: rootZ %.1f leanZ %.1f chasZ %.1f lift %.1f bounce %.1f rigDrop %.1f pcZ %.1f",
				rootZ, leanZ, chasZ, s_visualGroundLift, s_bounceOff, s_cur->mountSuspension.rigDropAuto,
				tpc ? tpc->position.z : 0);
			s_hkDvAccum = s_hkDvLatAccum = s_hkDYawAccum = 0;
			s_hkDrainAccum = s_hkDrainLatAccum = s_hkDrainYawAccum = 0;
		}
		//keep this in the session, the suspension debug globals are shared by every car
		s_cur->hkSuspensionDiagBody = (UInt32)s_hkBody;
		s_cur->hkSuspensionDiagFrame = DrivablesFrame();
		s_cur->hkSuspensionDiagImpulse = totalZ;
		s_cur->hkSuspensionDiagDeltaRaw = totalZ * massInv;
		{
			TrackedRollTrace::StageScope rollTraceSusp(TrackedRollDiagnostic::kSusp);
			HkApplySuspensionImpulse(s_hkWorldObj, totalZ, tx * s_cfg.hkLeverScale, ty * s_cfg.hkLeverScale);
		}
		HkBalanceMotorcycle(dt);
		{
			TrackedRollTrace::StageScope rollTraceTravel(TrackedRollDiagnostic::kTravel);
			TravelStop::Apply(veh, dt, front, rear, half);
		}
		BicycleStability::Update(dt, traceSuspension);
	}

	void HkApplySuspensionImpulse(UInt8* worldObject, float vertical, float torqueX, float torqueY)
	{
		if (!worldObject || vertical <= 0 || !std::isfinite(vertical)
			|| !std::isfinite(torqueX) || !std::isfinite(torqueY)) return;
		hkVector4 linear(0, 0, vertical, 0);
		ThisCall<void>(kFunc_ApplyLinearImpulse, worldObject, &linear);
		if (torqueX != 0 || torqueY != 0) {
			hkVector4 angular(torqueX, torqueY, 0, 0);
			ThisCall<void>(kFunc_ApplyAngularImpulse, worldObject, &angular);
		}
	}

	void HkApplyBodyImpulse(const hkVector4& linear, const hkVector4& angular)
	{
		if (!HkActive() || !std::isfinite(linear.x) || !std::isfinite(linear.y)
			|| !std::isfinite(linear.z) || !std::isfinite(angular.x)
			|| !std::isfinite(angular.y) || !std::isfinite(angular.z)) return;
		ThisCall<void>(kFunc_ApplyLinearImpulse, s_hkWorldObj, &linear);
		ThisCall<void>(kFunc_ApplyAngularImpulse, s_hkWorldObj, &angular);
		s_hkImpulsedThisFrame = true;
	}

	const char* HkSnagName(HavokBody::SnagKind kind)
	{
		if (kind == HavokBody::kSnagBelly) return "belly";
		if (kind == HavokBody::kSnagStep) return "step";
		if (kind == HavokBody::kSnagSeam) return "seam";
		return "none";
	}

	const char* HkSnagSupportName(HavokBody::SnagSupportMode mode)
	{
		if (mode == HavokBody::kSnagSupportFull) return "full";
		if (mode == HavokBody::kSnagSupportHighCentre) return "highcentre";
		if (mode == HavokBody::kSnagSupportBeached) return "beached";
		return "none";
	}

	static void HkFinishSnag(const char* reason)
	{
		if (s_snag.kind != HavokBody::kSnagNone)
			Log("evt: SNAG %s end %s mode %s after %.2fs lift %.3f",
				HkSnagName(s_snag.kind), reason,
				HkSnagSupportName(s_snag.supportMode), s_snag.assistTime,
				s_snag.liftDelta);
		s_snag.kind = HavokBody::kSnagNone;
		s_snag.assistTime = 0;
		s_snag.stalledTime = 0;
		s_snag.retryCooldown = kSnagRetryDelay;
	}

	void HkApplySnagAssist(TESObjectREFR* veh, float dt, float throttle,
		float serviceBrake, float handbrake, float headingVel, UInt32 filterInfo)
	{
		if (s_snag.probeCooldown > 0) s_snag.probeCooldown -= dt;
		if (s_snag.retryCooldown > 0) s_snag.retryCooldown -= dt;
		HavokBody::SnagSupportMode supportMode = HavokBody::ResolveSnagSupportMode(
			s_cur->springs.fWheelGnd, s_cur->springs.fWheelSupport, s_cur->springs.suspensionReachExcess,
			UsesPartialSupportRecovery(s_cfg));
		float snagSlip = HavokBody::DrivenAxleSlip(s_dynamics.patch[2].slipRatio,
			s_dynamics.patch[3].slipRatio);
		bool motionEligible = supportMode == HavokBody::kSnagSupportFull
			? HavokBody::SnagMotionEligible(headingVel, snagSlip,
				  kSnagSpeedMax, kSnagSlipMin)
			: supportMode == HavokBody::kSnagSupportHighCentre
				&& HavokBody::HighCentreMotionEligible(headingVel, kSnagSpeedMax);
		UInt32 gateMask = 0;
		if (!HkActive()) gateMask |= kSnagGateBody;
		//native tyres own ground response; a flat-ground burnout is not a hull snag
		if (s_cfg.bicycle || s_cfg.motorcycle || s_cfg.nativeTyreCollision) gateMask |= kSnagGateVehicle;
		if (!(fabsf(throttle) >= kSnagDemandMin
				&& serviceBrake < 0.1f && handbrake < 0.1f))
			gateMask |= kSnagGateInput;
		if (!motionEligible) gateMask |= kSnagGateMotion;
		if (supportMode == HavokBody::kSnagSupportNone) gateMask |= kSnagGateSupport;
		if (s_airborne || s_rollover || s_fWallNear || s_fCollTimer > 0)
			gateMask |= kSnagGateEnvironment;
		if (s_landingGate.flight || s_landingGate.candidate
			|| s_landCaptureTime > 0 || s_landReboundTime > 0)
			gateMask |= kSnagGateLanding;
		if (!HavokBody::Finite(s_hkFrame.upDot) || !HavokBody::Finite(s_fPitchApply)
			|| !HavokBody::Finite(s_fRollApply) || s_hkFrame.upDot < 0.88f || SupportRide::OffLevel()
			|| fabsf(s_fPitchApply) >= 18.0f || fabsf(s_fRollApply) >= 15.0f)
			gateMask |= kSnagGateAttitude;
		HavokBody::SnagSupportMode previousMode = s_snag.supportMode;
		s_snag.gateMask = gateMask;
		s_snag.drivenSlip = snagSlip;
		if (gateMask) {
			if (s_snag.kind != HavokBody::kSnagNone) HkFinishSnag("gate");
			else {
				s_snag.stalledTime = 0;
				s_snag.direction = 0;
			}
			s_snag.supportMode = supportMode;
			return;
		}
		if (previousMode != supportMode) {
			if (s_snag.kind != HavokBody::kSnagNone) HkFinishSnag("support");
			else s_snag.stalledTime = 0;
		}
		s_snag.supportMode = supportMode;
		int direction = throttle < 0 ? -1 : 1;
		if (s_snag.direction && s_snag.direction != direction) {
			if (s_snag.kind != HavokBody::kSnagNone) HkFinishSnag("direction");
			else s_snag.stalledTime = 0;
		}
		s_snag.direction = direction;
		s_snag.stalledTime += dt;
		if (s_snag.stalledTime < kSnagCandidateTime || s_snag.retryCooldown > 0) return;

		if (s_snag.probeCooldown <= 0) {
			s_snag.probeCooldown = kSnagProbePeriod;
			float sh = sinf(s_fAlpha), ch = cosf(s_fAlpha);
			float front = EffectiveDynamicsFrontDistance(s_cfg);
			float rear = EffectiveDynamicsRearDistance(s_cfg);
			float radius = direction > 0 ? s_cfg.wheelRadF : s_cfg.wheelRadR;
			float axle = direction > 0 ? front : -rear;
			float lead = axle + direction * radius * 0.45f;
			float exit = axle + direction * (radius * 1.35f + 8.0f);
			float centerExpected = (s_cur->springs.fGndZ[0] + s_cur->springs.fGndZ[1]
									   + s_cur->springs.fGndZ[2] + s_cur->springs.fGndZ[3])
				* 0.25f;
			float leadExpected = direction > 0
				? (s_cur->springs.fGndZ[0] + s_cur->springs.fGndZ[1]) * 0.5f
				: (s_cur->springs.fGndZ[2] + s_cur->springs.fGndZ[3]) * 0.5f;
			float centerZ = 0, leadZ = 0, exitZ = 0;
			TESForm* centerBase = nullptr;
			TESForm* leadBase = nullptr;
			TESForm* exitBase = nullptr;
			HavokBody::SnagGeometry g;
			g.centerHit = ProbeGround(veh->position.x, veh->position.y, veh->position.z,
				filterInfo, &centerZ, nullptr, &centerBase, s_hkRef, veh);
			g.leadHit = ProbeGround(veh->position.x + sh * lead,
				veh->position.y + ch * lead, veh->position.z, filterInfo, &leadZ, nullptr,
				&leadBase, s_hkRef, veh);
			g.exitHit = ProbeGround(veh->position.x + sh * exit,
				veh->position.y + ch * exit, veh->position.z, filterInfo, &exitZ, nullptr,
				&exitBase, s_hkRef, veh);
			g.centerObject = centerBase != nullptr;
			g.leadObject = leadBase != nullptr;
			g.exitObject = exitBase != nullptr;
			g.centerRise = centerZ - centerExpected;
			g.leadRise = leadZ - leadExpected;
			g.exitRise = exitZ - leadExpected;
			s_snag.centerRise = g.centerRise;
			s_snag.leadRise = g.leadRise;
			s_snag.exitRise = g.exitRise;
			s_snag.centerBase = centerBase ? centerBase->refID : 0;
			s_snag.leadBase = leadBase ? leadBase->refID : 0;
			s_snag.exitBase = exitBase ? exitBase->refID : 0;
			s_snag.ramp = s_snagRampNear;
			s_snagProbeCount++;
			HavokBody::SnagKind kind = HavokBody::ClassifySnag(g, s_snagRampNear);
			if (kind != s_snag.kind) {
				Log("evt: SNAG classify %s mode %s hit %u%u%u rise %.1f/%.1f/%.1f base %08X/%08X/%08X ramp %u",
					HkSnagName(kind), HkSnagSupportName(s_snag.supportMode),
					g.centerHit ? 1 : 0, g.leadHit ? 1 : 0,
					g.exitHit ? 1 : 0, g.centerRise, g.leadRise, g.exitRise,
					s_snag.centerBase, s_snag.leadBase, s_snag.exitBase,
					s_snagRampNear ? 1 : 0);
				s_snag.kind = kind;
				s_snag.assistTime = 0;
				if (kind != HavokBody::kSnagNone) {
					s_snag.liftDelta = 0;
					s_snagAssistCount++;
					Log("evt: SNAG %s assist start mode %s dir %d speed %.2f slip %.2f vz %.2f support %.2f/%.2f/%.2f/%.2f reach %.2f/%.2f/%.2f/%.2f",
						HkSnagName(kind), HkSnagSupportName(s_snag.supportMode),
						direction, headingVel, snagSlip, s_fVertVel,
						s_cur->springs.fWheelSupport[0], s_cur->springs.fWheelSupport[1],
						s_cur->springs.fWheelSupport[2], s_cur->springs.fWheelSupport[3],
						s_cur->springs.suspensionReachExcess[0], s_cur->springs.suspensionReachExcess[1],
						s_cur->springs.suspensionReachExcess[2], s_cur->springs.suspensionReachExcess[3]);
				}
			}
		}
		if (s_snag.kind == HavokBody::kSnagNone) return;
		if (s_snag.assistTime >= kSnagAssistDuration) {
			HkFinishSnag("limit");
			return;
		}
		hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		float massInv = body->motion.bodyMassInv;
		if (massInv <= 0) {
			HkFinishSnag("mass");
			return;
		}
		float delta = HavokBody::SnagLiftDelta(s_snag.kind, dt, s_fVertVel);
		s_snag.assistTime += dt;
		s_snag.liftDelta += delta;
		if (delta <= 0) return;
		float impulse = HavokBody::VerticalDeltaToImpulse(delta, 1.0f / massInv)
			* s_hkImpScale;
		__declspec(align(16)) float v[4] = {0, 0, impulse, 0};
		ThisCall<void>(kFunc_ApplyLinearImpulse, s_hkWorldObj, &v);
		s_hkImpulsedThisFrame = true;
	}

	void HkPoseVehicle(TESObjectREFR* veh)
	{
		if (!HkActive() || !s_hkRef) return;
		if (s_hkLeanDiag == 0) Log("hkPose: running");
		s_fAlpha = s_hkFrame.heading;
		s_heading = s_fAlpha;
		if (OneBody::IsHull(veh->refID)) {
			s_moveWX = s_moveWY = 0;
			return;
		}
		SetAngleZ(veh, 0, 0, s_fAlpha);
		TeleportActor((Actor*)veh, s_hkRef->position);
		s_moveWX = s_moveWY = 0;
	}

	float RolloverHullClearance(NiAVObject* rot, TESObjectREFR* veh,
		const float* ground, const bool* hit, const float* side, const float* forward,
		float planePitch, float planeRoll, float sinHeading, float cosHeading,
		DrivingDynamics::SupportPose* poseOut)
	{
		DrivingDynamics::SupportPose local;
		DrivingDynamics::SupportPose& outPose = poseOut ? *poseOut : local;
		if (!rot || !veh || !s_cfg.rolloverSupportHull) return 1000.0f;
		const DrivingDynamics::SupportPoint* supportHull = nullptr;
		size_t supportHullCount = 0;
		if (!ResolveSupportHull(s_cfg.rolloverSupportHull, supportHull, supportHullCount))
			return 1000.0f;
		float slopeForward = tanf(planePitch);
		float slopeLeft = -tanf(planeRoll);
		float groundZ = 0;
		int groundCount = 0;
		int groundIndex[4] = {};
		for (int w = 0; w < 4; w++) {
			if (!hit[w]) continue;
			groundIndex[groundCount] = w;
			groundCount++;
		}
		if (groundCount < 3) return 1000.0f;
		if (groundCount == 3) {
			int a = groundIndex[0], b = groundIndex[1], c = groundIndex[2];
			float f1 = forward[b] - forward[a], l1 = side[b] - side[a];
			float f2 = forward[c] - forward[a], l2 = side[c] - side[a];
			float z1 = ground[b] - ground[a], z2 = ground[c] - ground[a];
			float nx = l1 * z2 - z1 * l2;
			float ny = z1 * f2 - f1 * z2;
			float nz = f1 * l2 - l1 * f2;
			if (fabsf(nz) < 0.001f) return 1000.0f;
			slopeForward = -nx / nz;
			slopeLeft = -ny / nz;
		}
		for (int i = 0; i < groundCount; i++) {
			int w = groundIndex[i];
			groundZ += ground[w] - slopeForward * forward[w] - slopeLeft * side[w];
		}
		DrivingDynamics::SupportPose& pose = outPose;
		const float* rotation = rot->m_transformWorld.rotate;
		for (int i = 0; i < 9; i++) pose.rotation[i] = rotation[i];
		pose.scale = rot->m_transformWorld.scale;
		//the creature skeleton offsets RotControl in world space; hull samples are actor-local chassis points
		//and must use the actor datum or the recovery arc can be measured hundreds of units underground
		s_dbgHullAnchorZ = rot->m_transformWorld.translate.z - veh->position.z;
		pose.worldX = veh->position.x;
		pose.worldY = veh->position.y;
		pose.worldZ = veh->position.z;
		pose.vehicleX = veh->position.x;
		pose.vehicleY = veh->position.y;
		pose.groundZ = groundZ / groundCount;
		pose.groundSlopeX = slopeForward * sinHeading + slopeLeft * cosHeading;
		pose.groundSlopeY = slopeForward * cosHeading - slopeLeft * sinHeading;
		return DrivingDynamics::SupportHullClearance(supportHull, supportHullCount, pose);
	}

	void LogRolloverVisualState(TESObjectREFR* veh, const char* phase)
	{
		UInt8* root = GetVehicleNode(veh);
		if (!root) return;
		NiAVObject* base = (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)(root, "Base");
		NiAVObject* rot = (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)(root, "RotControl");
		if (!base || !rot) return;
		Log("evt: ROLLOVER visual %s base L %.1f/%.1f/%.1f W %.1f/%.1f/%.1f f %08X rot L %.1f/%.1f/%.1f W %.1f/%.1f/%.1f f %08X actor %.1f/%.1f/%.1f",
			phase,
			base->m_transformLocal.translate.x, base->m_transformLocal.translate.y, base->m_transformLocal.translate.z,
			base->m_transformWorld.translate.x, base->m_transformWorld.translate.y, base->m_transformWorld.translate.z,
			base->m_flags,
			rot->m_transformLocal.translate.x, rot->m_transformLocal.translate.y, rot->m_transformLocal.translate.z,
			rot->m_transformWorld.translate.x, rot->m_transformWorld.translate.y, rot->m_transformWorld.translate.z,
			rot->m_flags, veh->position.x, veh->position.y, veh->position.z);
	}

	//main-thread drain of the solver-flagged keyframed contact: match the body
	//against the hull registry and wake that hull into real physics
	bool HkDrainBumpCandidate(TESObjectREFR* vehicle, const Config& config, const CarCrushClimb::Input& input, float speed)
	{
		if (!vehicle || s_hkContactSlot >= kContactListenerSlotCount) return true;
		auto& slot = s_hkListenerSlots[s_hkContactSlot];
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		if (slot.proxyRefID != s_hkProxyID || slot.body != HkCurrentProxyBody()) return true;
		UInt8* cand = (UInt8*)InterlockedExchange(&slot.bumpCandidate, 0);
		if (!cand) return true;
		UInt32 after = 0, ids[64];
		for (;;) {
			UInt32 count = OneBody::CopyHullRefsAfter(after, ids, _countof(ids), true);
			if (!count) break;
			after = ids[count - 1];
			for (UInt32 n = 0; n < count; ++n) {
				UInt32 hullID = ids[n];
				if (!hullID || AnySessionDriving(hullID) || OneBody::IsBumped(hullID)) continue;
				auto form = LookupForm(hullID);
				if (!form || form->typeID != kFormType_TESObjectREFR) continue;
				auto hull = (TESObjectREFR*)form;
				if (!hull->parentCell || HkResolveBody(hull, &worldObj, &root) != cand) continue;
				if (CarCrush::IsCrushed(hullID) || CarCrush::IsClaiming(hullID)) return true;
				//the solver contact belongs to this listener; offer ownership before making the parked hull dynamic
				auto session = s_cur;
				const UInt32 proxy = s_hkProxyID, vehicleID = vehicle->refID;
				if (!CarCrushClimb::Contact(vehicle, hullID, config, input)) return false;
				if (s_cur != session || s_hkProxyID != proxy || s_vehRefID != vehicleID) return false;
				if (config.parkedBump && !CarCrush::IsCrushed(hullID) && !CarCrush::IsClaiming(hullID)) OneBody::Bump(hullID, speed);
				return s_cur == session && s_hkProxyID == proxy && s_vehRefID == vehicleID;
			}
		}
		return true;
	}

	//a push-only hull forgives the first knock, the second within the window turns the actor on the rider
	struct GraceHit {
		UInt32 refID;
		DWORD at;
	};
	static GraceHit s_graceHits[16] = {};
	constexpr DWORD kGraceWindowMs = 20000;

	static bool SecondKnock(UInt32 refID)
	{
		DWORD now = GetTickCount();
		GraceHit* free = nullptr;
		for (GraceHit& hit : s_graceHits) {
			if (hit.refID && (DWORD)(now - hit.at) > kGraceWindowMs) hit.refID = 0;
			if (hit.refID == refID) {
				hit.at = now;
				return true;
			}
			if (!hit.refID && !free) free = &hit;
		}
		if (free) *free = {refID, now};
		return false;
	}

	void HkForwardSweep(TESObjectREFR* veh, bool pushOnly)
	{
		//real collisions resolve before the gameplay systems: the hull bounces off standing
		//actor capsules and unbroken props. sweep ahead at speed, ragdoll actors so their
		//capsules release, and break destructibles with the authored energy cost applied
		//as a real impulse, so the car arrives at things already resolved
		if (!veh || !HkActive()) return;
		auto* session = s_cur;
		UInt32 vehicleID = veh->refID, world = SpawnedActorWorld();
		float speed = fabsf(s_cur->planarMotion.speed);
		if (speed < s_cfg.runOverMinSpeed * 0.5f) return;
		UInt32 fi = VehicleFilterInfo(veh, 37);
		float range = speed * 0.30f;
		if (range < 80.0f) range = 80.0f;
		else if (range > 320.0f) range = 320.0f;
		float dir = s_cur->planarMotion.speed >= 0 ? 1.0f : -1.0f;
		float sh = sinf(s_fAlpha) * dir, ch = cosf(s_fAlpha) * dir;
		float lx = -cosf(s_fAlpha), ly = sinf(s_fAlpha);
		float halfW = EffectiveDynamicsHalfTrack(s_cfg, 62.5f) * 0.8f;
		float nose = (s_cur->planarMotion.speed >= 0 ? EffectiveDynamicsFrontDistance(s_cfg)
													 : EffectiveDynamicsRearDistance(s_cfg))
			+ 10.0f;
		float oz = veh->position.z + 45.0f;
		for (int c = -1; c <= 1; c++) {
			//a previous hit can dispatch ondeath and end the ride or change worlds
			if (s_cur != session || SpawnedActorWorld() != world || s_vehRefID != vehicleID
				|| ResolveVehicleRef() != veh || !HkActive()) return;
			float ox = veh->position.x + sh * nose + lx * halfW * c;
			float oy = veh->position.y + ch * nose + ly * halfW * c;
			float frac = 1.0f;
			UInt32 actorID = 0;
			TESObjectREFR* owner = nullptr;
			UInt8* hitBody = nullptr;
			if (!ProbeRay(ox, oy, oz, ox + sh * range, oy + ch * range, oz,
					fi, &frac, &actorID, &owner, nullptr, &hitBody))
				continue;
			if (actorID) {
				TESForm* f = LookupForm(actorID);
				if (!f || !f->IsActor()) continue;
				Actor* victim = (Actor*)f;
				if ((TESObjectREFR*)victim == veh
					|| ((Actor*)PlayerCharacter::GetSingleton() == victim && s_playerSession.driving)
					|| victim->GetDead() || !victim->baseProcess || RaceActorCollision::Ignores(vehicleID, victim)
					|| IsRegisteredVehicleActor(victim) || RideVehicleForDriver(actorID)
					|| SeatOccupancy::IsSeatedOccupant(actorID) || IsCombatSurrogate(actorID))
					continue;
				bool recent = false;
				for (UInt32 r = 0; r < s_recentHitCount; r++)
					if (s_recentHits[r].refID == victim->refID) {
						recent = true;
						break;
					}
				if (recent || s_recentHitCount >= 16) continue;
				s_recentHits[s_recentHitCount].refID = victim->refID;
				s_recentHits[s_recentHitCount].cooldown = s_cfg.runOverCooldown;
				s_recentHitCount++;
				//pushing an actor with no loaded 3d races the ai thread walking its tree
				NiNode* root = victim->GetRefNiNode();
				if (!root) continue;
				float victimMass = OrganicHits::ActorMass(victim);
				OrganicHits::Hit(vehicleID, victimMass, speed / 70.0f, victim->position);
				float launch = RunOverPush::LaunchSpeed(speed / 70.0f, s_cfg.mass, victimMass);
				bool ragdoll = pushOnly || speed >= s_cfg.runOverDamageMinSpeed;
				auto body = (hkpWorldObject*)hitBody;
				TESForm* base = victim->baseForm;
				Log("sweep: actor %08X base %08X veh %08X speed gu %.0f launch %.1f m/s %s "
					"pos %.1f/%.1f/%.1f hit %.1f/%.1f/%.1f body %p layer %u group %04X root %p flags %08X life %u",
					actorID, base ? base->refID : 0, vehicleID, speed, launch, ragdoll ? "ragdoll" : "shove",
					victim->position.x, victim->position.y, victim->position.z,
					ox + sh * range * frac, oy + ch * range * frac, oz, body,
					body ? body->layerType & 0x7F : 0, body ? body->group : 0,
					root, root->m_flags, victim->lifeState);
				RunOverPush::Hit(victim, veh, launch, sh, ch, ragdoll, true, s_cfg);
				if (s_cur != session || SpawnedActorWorld() != world || s_vehRefID != vehicleID
					|| ResolveVehicleRef() != veh || !HkActive()) return;
				f = LookupForm(actorID);
				if (f != victim || !f->IsActor() || victim->baseForm != base
					|| victim->GetDead() || !victim->baseProcess || RaceActorCollision::Ignores(vehicleID, victim)) continue;
				float damageMinSpd = s_cfg.runOverDamageMinSpeed;
				if (!pushOnly && speed >= damageMinSpd) {
					Actor* source = CurrentDriverActor();
					victim->DamageHealthAndFatigue(speed * s_cfg.runOverDamageMult, 0,
						source);
				}
				Log("sweep: cleared %08X ahead at %.0f", actorID, speed);
				if (pushOnly && SecondKnock(victim->refID)) {
					Log("sweep: %08X knocked twice, turns on the rider", actorID);
					ProvokeRider(victim->refID, kCombatProxy_Ram);
				}
			} else if (owner && !pushOnly) {
				//a parked hull ahead wakes into real physics before the hit lands,
				//the solver then resolves the collision with authored masses
				if (CarCrush::IsCrushed(owner->refID)) continue;
				//defer speculative wakeup until the contact drain can arbitrate a prepared crush target
				if (s_engineOn && CarCrushClimb::Supports(s_cfg) && CarCrush::IsReady(owner->refID)) continue;
				if (!s_cfg.parkedBump) continue;
				if (OneBody::Bump(owner->refID, speed)) continue;
				float velAbs = speed / 70.0f;
				float energy = 0.5f * s_cfg.mass * velAbs * velAbs * 0.001f;
				RoadsideFx::Impact impact{{ox + sh * range * frac, oy + ch * range * frac, oz},
					{sh, ch, 0}, velAbs};
				PropImpactResult hit = DestroyRoadsideProp(owner, energy, &impact);
				if (hit.accepted && s_hkBody) {
					float lost = RoadsideContact::Retain(energy, hit.workKJ) - 1.0f;
					HkApplySpeedChange(s_hkWorldObj, *(float*)(s_hkBody + 0x1AC),
						s_cur->planarMotion.fvWX * lost, s_cur->planarMotion.fvWY * lost, 0);
				}
			}
		}
	}

	static void ArmRolloverRecovery()
	{
		RolloverPose::ArmRecovery(s_cur->rolloverPose, s_cfg);
	}

	//a follower vehicle's tumble belongs to the solver from the first frame: the
	//hull takes the trip rates and free-rolls with real contact while the
	//presentation follows it. an animated spin leaves the colliders level and the
	//visual clips the floor
	static void BeginFollowerTumble()
	{
		if (!s_hkFollowLive || s_cur->hkFollowSolverOwned) return;
		TESForm* f = LookupForm(s_hkFollowID);
		if (!f || f->typeID != kFormType_TESObjectREFR) return;
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		UInt8* body = HkResolveBody((TESObjectREFR*)f, &worldObj, &root);
		if (!body) return;
		Actor* veh = ResolveVehicle();
		float h = veh ? veh->rotation.z : 0;
		float sh = sinf(h), ch = cosf(h);
		constexpr float degToRad = 0.0174532925f;
		//roll spins about the forward axis, pitch about the lateral axis
		float rollW = s_rolloverVel * degToRad;
		float pitchW = s_rolloverPitchVel * degToRad;
		hkVector4 av(sh * rollW + ch * pitchW, ch * rollW - sh * pitchW, 0, 0);
		((hkpRigidBody*)body)->motion.SetAngularVelocity(&av);
		s_cur->hkFollowSolverOwned = true;
		s_cur->hkTumblePrevValid = false;
		Log("hk: follower tumble solver-owned, seed roll %.0f pitch %.0f deg/s",
			s_rolloverVel, s_rolloverPitchVel);
	}

	void BeginRollover(int wheel, float dir, float speed, float score, float startRoll, const char* reason)
	{
		if (s_cur->flightAuthority) return; //the rigid shell never enters car rollover
		if (HkActive()) return; //the solver owns rollovers, the body just rolls
		if (!AllowsSyntheticRollover(s_cfg)) return;
		if (s_rollover || s_tripCooldown > 0) return;
		RolloverPose::SeedTrip(s_cur->rolloverPose, wheel, dir, speed, score,
			startRoll, s_fPitchApply, s_fPitchVel, s_tumbleBounceHk);
		ArmRolloverRecovery();
		s_tripCooldown = 4.0f;
		QueueCollisionDamage(speed, true, 0.5f * s_cfg.mass * speed * speed * 0.001f);
		if (Actor* rolled = ResolveVehicle()) {
			VehicleImpact::Contact tumble;
			tumble.inwardSpeed = speed;
			tumble.energyKJ = 0.5f * s_cfg.mass * speed * speed * 0.001f;
			tumble.x = rolled->position.x;
			tumble.y = rolled->position.y;
			tumble.z = rolled->position.z;
			VehicleImpact::SubmitContact(tumble);
		}
		if (s_cur == &s_playerSession && !s_cur->passiveMotion) {
			DrivingCameraMotion::AddLandingKick(5.0f, -8.0f);
		}
		BeginFollowerTumble();
		Log("evt: TRIP %s wheel %d spd %.1f score %.2f dir %.0f target %.0f safe %u %.3f/%.3f",
			reason, wheel, speed, score, dir, s_rolloverTarget,
			s_rolloverRecoveryArmed ? 1 : 0, s_rolloverRecoveryDraw,
			s_cfg.rolloverRecoveryChance);
	}

	void BeginAirRollover(const LandingImpact& impact, float speed)
	{
		if (s_cur->flightAuthority) return; //the rigid shell never enters car rollover
		if (!AllowsSyntheticRollover(s_cfg)) return;
		if (s_rollover || HkActive()) return;
		float pitch = WrapDegrees(impact.pitch);
		float roll = WrapDegrees(impact.roll);
		float rollSignal = sinf(roll * 0.0174532925f);
		float dir = 0;
		if (fabsf(rollSignal) > 0.12f) dir = rollSignal > 0 ? 1.0f : -1.0f;
		else if (fabsf(impact.rollRate) > 4.0f) dir = impact.rollRate > 0 ? 1.0f : -1.0f;
		else dir = impact.pitchRate >= 0 ? 1.0f : -1.0f;
		RolloverPose::SeedAir(s_cur->rolloverPose, pitch, roll,
			impact.pitchRate, impact.rollRate, dir, s_tumbleBounceHk);
		ArmRolloverRecovery();
		s_tripCooldown = 4.0f;
		if (s_cur == &s_playerSession && !s_cur->passiveMotion) {
			DrivingCameraMotion::AddLandingKick(6.0f, -8.0f);
		}
		BeginFollowerTumble();
		Log("evt: TRIP air pose %.1f/%.1f rate %.1f/%.1f up %.2f spd %.1f target %.0f safe %u %.3f/%.3f",
			pitch, roll, impact.pitchRate, impact.rollRate, impact.upDot, speed, s_rolloverTarget,
			s_rolloverRecoveryArmed ? 1 : 0, s_rolloverRecoveryDraw,
			s_cfg.rolloverRecoveryChance);
	}

	//m/s under which, and seconds for which, a cycle lying over with no tyre down has stopped and is not at the top of an air
	constexpr float kCycleRestSpeed = 0.5f, kCycleRestSeconds = 0.3f;
	static float s_cycleRestTime = 0;

	void UpdateHkRollover(float dt)
	{
		if (!HkActive() || s_cfg.boat || s_cfg.fixedWing) {
			s_cur->motorcycleSideFallTime = 0;
			s_cur->motorcycleLanding = {};
			return;
		}
		hkpRigidBody* body = (hkpRigidBody*)s_hkBody;
		float linearSpeed = sqrtf(s_cur->planarMotion.fvWX * s_cur->planarMotion.fvWX + s_cur->planarMotion.fvWY * s_cur->planarMotion.fvWY
			+ s_fVertVel * s_fVertVel);
		const hkVector4& av = body->motion.angVelocity;
		float angularSpeed = sqrtf(av.x * av.x + av.y * av.y + av.z * av.z);
		float highestGround = s_cur->springs.fGndZ[0];
		for (int w = 1; w < 4; w++)
			if (s_cur->springs.fGndZ[w] > highestGround) highestGround = s_cur->springs.fGndZ[w];
		float groundGap = s_hkRef->position.z - highestGround;
		bool nearGround = fabsf(groundGap) < 200.0f;
		bool clearAir = DrivingDynamics::InClearAir(s_landingGate);
		//rider release cannot wait for the hull's recovery debounce: the held skeleton
		//would follow the bike through the ground during those .55 seconds.
		if (!s_aiDriving && !s_cur->passiveMotion && s_cfg.bicycle && !s_cfg.motorcycle
			&& !s_cfg.deckPropulsion && !s_mountPhase && nearGround && !clearAir && !s_impactBailoutPending) {
			//a cycle that rides ramps is down when it lies over on the surface in its tyres' reach, or with none in reach
			//against the world once its frame touches something. lying still by the world with no tyre standing it is
			//down whatever is beside it. in the air its tilt is attitude
			bool ramps = SupportRide::Enabled(), reach = false;
			for (int w = 0; w < 4; w++) reach = reach || s_cur->springs.fWheelGnd[w];
			float up = ramps && reach ? SupportRide::Up(s_hkFrame.upDot) : s_hkFrame.upDot;
			bool lying = ramps && !SupportRide::Touching() && !DeckSlopeRuntime::Turning()
				&& s_hkFrame.upDot < HavokBody::kRolloverEntryUp && linearSpeed < kCycleRestSpeed;
			//other banks step through here between the player's frames, the ramp ride is the player's
			if (ramps) s_cycleRestTime = lying ? s_cycleRestTime + dt : 0;
			HkBodyTouch touch;
			if ((up < HavokBody::kRolloverEntryUp && (!ramps || reach || HkRecentBodyTouch(0.05f, touch)))
				|| s_cycleRestTime >= kCycleRestSeconds) {
				s_cycleRestTime = 0;
				s_impactBailoutPending = true;
				Log("bicycle fall: armed at up %.3f, world up %.3f, recovery dwell %.3f, speed %.2f",
					up, s_hkFrame.upDot, s_hkRollover.tippedTime, linearSpeed);
			}
		} else if (s_cur == &s_playerSession) s_cycleRestTime = 0;
		HkBodyTouch riderTouch;
		bool riderEligible = !s_aiDriving && !s_cur->passiveMotion && !s_mountPhase
			&& !s_impactBailoutPending && s_cfg.motorcycle && s_cfg.bicycle && !s_cfg.hoverBike;
		bool supported = riderEligible && (SupportRide::Engaged() || HkRecentBodyTouch(0.05f, riderTouch));
		const auto& rotation = body->motion.motionState.transform.rotation;
		auto& landing = s_cur->motorcycleLanding;
		const auto& pitch = s_cur->motorcyclePitch;
		bool balanced = riderEligible && s_cur == &s_playerSession && s_driving && !s_cur->flightAuthority
			&& !s_rollover && !s_hkRollover.active && !s_cfgGlobal.easyRoads
			&& s_cfg.handlingPreset == DrivingDynamics::kHandlingBalanced;
		bool stunt = s_jumpGrace > 0 || pitch.raised || pitch.stoppie || pitch.gestureArmed || pitch.leanBack > 0;
		bool separated = s_airborne && !s_landingGate.candidate && (clearAir || !supported);
		MotorcycleRiderRelease::Advance(landing, balanced, stunt, s_landingGate.flight, separated, dt);
		float supportUp = SupportRide::Up(s_hkFrame.upDot);
		bool sideFall = MotorcycleRiderRelease::SlowSideFall(s_cur->motorcycleSideFallTime,
			riderEligible, supported, nearGround, clearAir, rotation.cr[2][2], rotation.cr[1][2], linearSpeed, dt);
		bool fall = MotorcycleRiderRelease::GroundedFall(riderEligible, supported, nearGround, clearAir, supportUp, dt);
		if (fall && MotorcycleRiderRelease::Recovering(landing, supportUp, s_hkFrame.upDot, angularSpeed)) {
			if (landing.remaining == MotorcycleRiderRelease::kRecovery)
				Log("motorcycle landing: catching support-up %.3f world-up %.3f rate %.2f", supportUp, s_hkFrame.upDot, angularSpeed);
			fall = false;
		}
		if (sideFall || fall) {
			s_impactBailoutPending = true;
			Log("motorcycle fall: rider released at support-up %.3f world-up %.3f speed %.2f recovery-dwell %.3f side-rest %u/%.3f",
				supportUp, s_hkFrame.upDot, linearSpeed, s_hkRollover.tippedTime,
				sideFall ? 1 : 0, s_cur->motorcycleSideFallTime);
		}
		HavokBody::PhysicalRolloverEvent event = HavokBody::AdvancePhysicalRollover(
			s_hkRollover, SupportRide::Up(s_hkFrame.upDot), linearSpeed, angularSpeed, nearGround, clearAir, dt,
			s_cfg.rolloverRecoveryDelay);
		MotorcycleTumbleTrace::Observe(dt, nearGround, clearAir, event);
		if (event == HavokBody::kPhysicalRolloverBegan) {
			ArmRolloverRecovery();
			//an ai rider catches a ride that tips over under this pace on a foot and stands it up, a fall at speed throws it
			constexpr float kFootDownSpeed = 2.0f;
			bool caught = s_aiDriving && !s_cur->passiveMotion && HasExposedRider(s_cfg) && !s_cfg.hoverBike
				&& !s_cfg.livingMount && linearSpeed < kFootDownSpeed;
			bool thrown = s_impactBailoutPending;
			//an exposed rider never rides a flip glued to the deck, come off as a
			//ragdoll instead, ai rides clear the pending in their own pass
			if (!s_cur->passiveMotion && HasExposedRider(s_cfg)) s_impactBailoutPending = true;
			if (caught) s_impactBailoutPending = thrown;
			Log("evt: HK ROLLOVER began up %.2f speed %.1f angular %.2f safe %u %.3f/%.3f",
				s_hkFrame.upDot, linearSpeed, angularSpeed,
				s_rolloverRecoveryArmed ? 1 : 0, s_rolloverRecoveryDraw,
				s_cfg.rolloverRecoveryChance);
			if (caught) {
				Log("evt: HK ROLLOVER ai caught it on a foot, righting in place");
				RecoverVehicle();
				s_hkRollover.restTime = 0;
			}
		} else if (event == HavokBody::kPhysicalRolloverEnded) {
			s_rolloverRecoveryArmed = s_rolloverRecovering = false;
			s_rolloverRecoveryDraw = 1.0f;
			Log("evt: HK ROLLOVER naturally upright");
		} else if (!s_cur->passiveMotion && event == HavokBody::kPhysicalRolloverReady
			&& (s_rolloverRecoveryArmed || s_aiDriving) && !s_mountPhase) {
			if (s_aiDriving) {
				//the fade machine only runs in the player pass, and an npc always rights
				//rather than rolling the player's recovery chance. restTime resets so a
				//failed search waits another settle window instead of probing every frame
				Log("evt: HK ROLLOVER ai settled after %.2fs, righting in place",
					s_hkRollover.episodeTime);
				RecoverVehicle();
				s_hkRollover.restTime = 0;
			} else {
				Log("evt: HK ROLLOVER settled after %.2fs, righting behind a fade",
					s_hkRollover.episodeTime);
				BeginRecovery(RecoveryPolicy::Cause::Automatic);
			}
		}
	}
}
