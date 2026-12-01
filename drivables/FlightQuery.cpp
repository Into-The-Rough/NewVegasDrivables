#include "drivables/RaceActorCollision.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/Log.h"
#include "drivables/TyreContactPartners.h"
#include "internal/class_vtbls.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/LooseBody.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/RecoveryHeuristic.h"
#include "drivables/VehicleBailout.h"
#include "drivables/VehicleRadio.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/OneBody.h"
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
#include "drivables/HavokPhysics.h"
#include "drivables/FlightQuery.h"

namespace FlightQuery
{
	constexpr UInt32 kFunc_hkWorldLinearCast = 0xC92430;
	constexpr UInt32 kFunc_hkCollidableCtor = 0xCD2D80;
	constexpr UInt32 kFunc_hkBoxShapeCtor = 0xC9DDB0;

	static std::uint32_t s_caps = 0;
	static UInt32 s_mainThreadId = 0;
	static double s_qpcToMicros = 0;
	static UInt32 s_lastAnomalyTick = 0;

	static bool AnomalyWindow()
	{
		UInt32 t = GetTickCount();
		if (t - s_lastAnomalyTick < 1000) return false;
		s_lastAnomalyTick = t;
		return true;
	}

	static bool BytesMatch(UInt32 addr, const UInt8* bytes, UInt32 len)
	{
		return memcmp((const void*)addr, bytes, len) == 0;
	}

	static bool IsParkedHullRefID(UInt32 refID)
	{
		if (!refID) return false;
		for (const auto& kv : Drivables::s_parkedHull)
			if (kv.first == refID || kv.second == refID) return true;
		return false;
	}

	static void __fastcall CollectorNoopDtor(void*, void*, UInt32) {}
	static void __fastcall CollectorNoopReset(void*, void*) {}
	static void __fastcall CollectorAddCdPoint(FixedCollector* self, void*, const HkCdPointView& pt)
	{
		self->Classify(pt);
	}

	//slot 0 dtor, slot 1 addCdPoint, slot 2 reset, mirrored from 0x10C476C
	static const void* const s_collectorVtbl[3] = {
		(const void*)&CollectorNoopDtor,
		(const void*)&CollectorAddCdPoint,
		(const void*)&CollectorNoopReset
	};

	void FixedCollector::Prepare(FlightShell::CastKind k, bool start, const Params* p,
		const void* self, std::uint16_t group, std::uint32_t selfRefID)
	{
		vtbl = s_collectorVtbl;
		earlyOut = 3.402823e38f;
		selfCollidable = self;
		params = p;
		kind = k;
		startTrack = start;
		sourceGroup = group;
		sourceRefID = selfRefID;
		hasObstruction = hasSupport = trafficVeto = startOverlap = false;
		obstructionFrac = supportFrac = 1.0f;
		obstructionPoint = startPoint = supportPoint = {};
		obstructionNormal[0] = obstructionNormal[1] = obstructionNormal[2] = 0;
		supportNormal[0] = supportNormal[1] = supportNormal[2] = 0;
		trafficRefID = obstructionRefID = startRefID = 0;
		trafficFrac = 1.0f;
		supportRefID = 0;
		hitCount = 0;
		rejectMask = 0;
		layerMask = 0;
		own[0] = own[1] = nullptr;
	}

	void FixedCollector::Classify(const HkCdPointView& pt)
	{
		hitCount++;
		float w = pt.fraction;
		if (!_finite(w) || !_finite(pt.normal[0]) || !_finite(pt.normal[1]) || !_finite(pt.normal[2])) {
			rejectMask |= FlightShell::kReject_NonFinite;
			if (params->driveSurface && AnomalyWindow())
				Log("race cast invalid: ref %08X start %u fraction %.9g normal %.9g/%.9g/%.9g position %.9g/%.9g/%.9g",
					sourceRefID,startTrack,w,pt.normal[0],pt.normal[1],pt.normal[2],pt.pos[0],pt.pos[1],pt.pos[2]);
			return;
		}
		if (params->driveSurface && (!_finite(pt.pos[0]) || !_finite(pt.pos[1]) || !_finite(pt.pos[2]))) {
			rejectMask |= FlightShell::kReject_NonFinite;
			if (AnomalyWindow())
				Log("race cast invalid position: ref %08X start %u fraction %.9g normal %.9g/%.9g/%.9g position %.9g/%.9g/%.9g",
					sourceRefID,startTrack,w,pt.normal[0],pt.normal[1],pt.normal[2],pt.pos[0],pt.pos[1],pt.pos[2]);
			return;
		}
		if (!startTrack && (w < 0 || w > 1.0f)) {
			rejectMask |= FlightShell::kReject_OutOfRange;
			if (params->driveSurface && AnomalyWindow())
				Log("race cast invalid fraction: ref %08X fraction %.9g normal %.9g/%.9g/%.9g position %.9g/%.9g/%.9g",
					sourceRefID,w,pt.normal[0],pt.normal[1],pt.normal[2],pt.pos[0],pt.pos[1],pt.pos[2]);
			return;
		}
		UInt8* rootA = pt.cdBodyA ? ThisCall<UInt8*>(Drivables::kFunc_CdBodyRoot, pt.cdBodyA) : nullptr;
		UInt8* rootB = pt.cdBodyB ? ThisCall<UInt8*>(Drivables::kFunc_CdBodyRoot, pt.cdBodyB) : nullptr;
		bool oursA = rootA == selfCollidable;
		bool oursB = rootB == selfCollidable;
		float nx = pt.normal[0], ny = pt.normal[1], nz = pt.normal[2];
		if (oursB && !oursA) { nx = -nx; ny = -ny; nz = -nz; }	//0xda70e0 swaps a/b and negates normal xyz
		UInt8* other = oursA ? rootB : rootA;
		if (other && (other == own[0] || other == own[1])) {
			rejectMask |= FlightShell::kReject_SourceGroup;
			return;
		}

		bool traffic = false;
		bool supportable = false;
		UInt32 refID = 0;
		UInt32 baseID = 0;
		UInt32 layer = 0xFF;
		UInt16 group = 0;
		UInt8 motionDiag = 0xFF;
		if (oursA == oursB || !other) {
			//cannot resolve the sides, keep the hit as a plain obstruction
			if (params->strictRecovery || params->driveSurface) rejectMask |= FlightShell::kReject_ClutterRoot;
			if (!params->strictRecovery && AnomalyWindow()) Log("FlightQuery: unresolved cast sides, hit kept as obstruction");
		} else {
			UInt32 otherFilter = *(UInt32*)(other + 0x1C);
			layer = otherFilter & 0x7F;
			layerMask |= 1u << (layer < 31 ? layer : 31);
			group = (UInt16)(otherFilter >> 16);
			if (group && group == sourceGroup) {
				//the copied live filter excludes these, record any that slip through
				rejectMask |= FlightShell::kReject_SourceGroup;
				return;
			}
			bool isEntity = *(UInt8*)(other + 0x18) == 1;	//+0x18 broadphase handle type, 1 = entity
			//an actor's door sensor box, 0x8E4E50 hangs it on the high process with no ref and it stands for no body
			if (!isEntity && layer == LAYER_DOORDETECTION) return;
			UInt8* owner = nullptr;
			UInt8 motion = 0xFF;
			if (isEntity) {
				owner = other + *(SInt8*)(other + 0x10);	//+0x10 signed owner offset
				motion = *(UInt8*)(owner + 0xE8);			//+0xE8 hkpMotion type
				motionDiag = motion;
			} else {
				UInt8* wo = other - 0x10;					//collidable sits at worldobject+0x10
				if (*(UInt8*)(wo + 0x28) == 2) owner = wo;	//+0x28 collision type, 2 = phantom
			}
			if (!isEntity && !owner) {
				rejectMask |= FlightShell::kReject_ClutterRoot;
				if (params->parkedRighting) Log("FlightQuery: parked pose meets an unowned root, layer %u handle type %u start %u", layer, (UInt32) * (UInt8*)(other + 0x18), startTrack ? 1u : 0u);
				if (params->strictRecovery || params->driveSurface) {
					const FlightShell::Vec3 at{pt.pos[0] * FlightShell::kGameUnitsPerHavokPos, pt.pos[1] * FlightShell::kGameUnitsPerHavokPos, pt.pos[2] * FlightShell::kGameUnitsPerHavokPos};
					if (startTrack) {
						//a start contact that carries a normal keeps its own place
						if (!startOverlap) {
							startRefID = 0;
							startPoint = at;
						}
						startOverlap = true;
					} else {
						if (!hasObstruction || w < obstructionFrac) {
							obstructionFrac = w;
							obstructionRefID = 0;
							obstructionPoint = at;
						}
						hasObstruction=true; earlyOut=(std::min)(earlyOut,w);
					}
					return;
				}
				if (AnomalyWindow()) Log("FlightQuery: unclassified hit root, layer %u, ignored", layer);
				return;
			}
			if (owner && Drivables::TyreContactPartners::Ignores(*(void* const*)selfCollidable,
				oursA ? pt.cdBodyA : pt.cdBodyB, owner)) return;
			TESObjectREFR* ref = Drivables::HkWorldObjGetParentRef(owner);
			if (ref) {
				refID = ref->refID;
				if (ref->baseForm) baseID = ref->baseForm->refID;
			}
			bool excluded = false;
			for (unsigned slot = 0; refID && slot < Params::kExcludeSlots && !excluded; ++slot)
				excluded = refID == params->excludeRefID[slot];
			if (refID && (refID == sourceRefID || excluded || (!params->strictRecovery && !params->driveSurface && Drivables::SeatOccupancy::IsSeatedOccupant(refID)))) {
				//the proxy's own bodies, the vehicle creature, the mounted driver and
				//the boarding or riding passenger all belong to the hull, self not
				//traffic, a passenger walking to the mount must never veto the session
				rejectMask |= FlightShell::kReject_SourceGroup;
				return;
			}
			if (!params->strictRecovery && Drivables::RaceActorCollision::Ignores(sourceRefID, ref)) {
				rejectMask |= FlightShell::kReject_ActorImpact;
				return;
			}
			auto isVehicleHull = [&] {
				return ref && (Drivables::IsRegisteredVehicleActor(ref) || IsParkedHullRefID(refID) || Drivables::OneBody::IsHull(refID));
			};
			//driving and recovery retain every obstruction without a fleet-wide identity scan.
			bool vehicle = !params->strictRecovery && !params->driveSurface && isVehicleHull();
			bool actor = !vehicle && ref && ref->IsActor();
			//character and creature both implement IsActor; native run-over owns their response
			if (actor && params->allowActorImpact && !params->strictRecovery && !params->driveSurface) {
				rejectMask |= FlightShell::kReject_ActorImpact;
				return;
			}
			if (isEntity && !vehicle && !actor && params->piloted && params->looseLimit > 0 && LooseBody::Eligible(layer) && !isVehicleHull()) {
				//a piloted ride bats a light loose body aside as a driven hull does. +0x1AC the motion's inverse mass, +0x1F8 the motion a settled body keeps, its type at +0x08 and inverse mass at +0xCC
				const UInt8* saved = LooseBody::Settled(motion) ? *(const UInt8* const*)(owner + 0x1F8) : nullptr;
				if (LooseBody::Light(LooseBody::RealMass(motion, *(const float*)(owner + 0x1AC), saved != nullptr, saved ? *(saved + 0x08) : 0, saved ? *(const float*)(saved + 0xCC) : 0), params->looseLimit)) {
					if (AnomalyWindow()) Log("FlightQuery: a piloted cast bats loose body %08X aside, motion %u, under %.1f", refID, (UInt32)motion, params->looseLimit);
					return;
				}
			}
			if (vehicle) {
				traffic = true;
				rejectMask |= FlightShell::kReject_VehicleRoot;
			} else if (!isEntity) {
				if (layer == LAYER_CHARCONTROLLER) {	//a controller phantom is a live actor
					traffic = true;
					rejectMask |= FlightShell::kReject_ActorRoot;
				} else {
					rejectMask |= FlightShell::kReject_ClutterRoot;
					if (params->parkedRighting) Log("FlightQuery: parked pose meets a phantom, layer %u ref %08X base %08X start %u", layer, refID, baseID, startTrack ? 1u : 0u);
					if (params->driveSurface && AnomalyWindow())
						Log("FlightQuery: phantom hit track %u w %.4f layer %u ref %08X base %08X at %.0f/%.0f/%.0f controller %d", startTrack ? 1u : 0u, w, layer, refID, baseID,
							pt.pos[0] * FlightShell::kGameUnitsPerHavokPos, pt.pos[1] * FlightShell::kGameUnitsPerHavokPos, pt.pos[2] * FlightShell::kGameUnitsPerHavokPos,
							params->characterController ? 1 : 0);
					//a piloted ride and a character controller pass through every phantom but another controller, a trigger or zone is a sensor
					if (params->piloted || params->characterController) return;
					if (params->strictRecovery || params->driveSurface) {
						const FlightShell::Vec3 at{pt.pos[0] * FlightShell::kGameUnitsPerHavokPos, pt.pos[1] * FlightShell::kGameUnitsPerHavokPos, pt.pos[2] * FlightShell::kGameUnitsPerHavokPos};
						if (startTrack) {
							if (!startOverlap) {
								startRefID = refID;
								startPoint = at;
							}
							startOverlap = true;
						} else {
							if (!hasObstruction || w < obstructionFrac) {
								obstructionFrac = w;
								obstructionRefID = refID;
								obstructionPoint = at;
							}
							hasObstruction=true; earlyOut=(std::min)(earlyOut,w);
						}
						return;
					}
					if (AnomalyWindow()) Log("FlightQuery: non controller phantom hit, layer %u, ignored", layer);
					return;
				}
			} else if (actor && layer == LAYER_DEADBIP) {
				//ragdolls are clutter, not a traffic veto
				rejectMask |= FlightShell::kReject_ClutterRoot;
			} else if (actor) {
				traffic = true;
				rejectMask |= FlightShell::kReject_ActorRoot;
			} else if ((!params->strictRecovery && motion == hkpMotion::kMotionType_KeyframedRigid)
				|| motion == hkpMotion::kMotionType_FixedRigid) {
				supportable = true;	//static or keyframed world geometry
			} else {
				rejectMask |= FlightShell::kReject_ClutterRoot;
			}
		}

		if (params->strictRecovery && params->recoveryEscape && supportable && !traffic
			&& kind == FlightShell::kCastRouteSegment && (startTrack || w <= 0.001f)) {
			const auto& d = params->recoveryDirection;
			float normal2 = nx * nx + ny * ny + nz * nz;
			float separating = nx * d.x + ny * d.y + nz * d.z;
			//0xda70e0 swaps the bodies and negates xyz; positive dot leaves this contact.
			if (normal2 > 0.5f && normal2 < 1.5f && d.x*d.x + d.y*d.y + d.z*d.z > 0.5f
				&& (separating > 0.01f || (!startTrack && nz >= params->supportMinNormalZ
					&& separating >= -0.0001f))) return;
		}

		if (params->hoverContact && !params->strictRecovery && !params->driveSurface
			&& kind == FlightShell::kCastSafety && oursA != oursB && other) {
			const auto& d = params->hoverDirection;
			float normal2 = nx*nx + ny*ny + nz*nz;
			//native contact normals point out of the obstacle; tangent and separating
			//motion must not prune a different wall later in the cast
			if (normal2 > .5f && normal2 < 1.5f && d.x*d.x+d.y*d.y+d.z*d.z > .5f
				&& nx*d.x+ny*d.y+nz*d.z >= -.0001f) return;
		}
		if (params->driveSurface && !params->strictRecovery) {
			float separating=nx*params->driveDirection.x+ny*params->driveDirection.y+nz*params->driveDirection.z;
			separating+=params->driveYaw*(-nx*(pt.pos[1]*FlightShell::kGameUnitsPerHavokPos-params->driveOrigin.y)
				+ny*(pt.pos[0]*FlightShell::kGameUnitsPerHavokPos-params->driveOrigin.x));
			if (oursA!=oursB && other && separating>.01f && (startTrack || w<.001f)) return;
			//a predicted pose's height is a guess, so the surface it is guessing about cannot
			//be a wall at any angle. placed scenery carries a reference, the landscape does not
			if (params->predictedPose && supportable && !refID) return;
			//a hull swept in the road's attitude starts where it is or where the sweep before it ended,
			//world geometry it starts inside is that attitude's error, the cast reports ground it starts in at w 0
			if (params->predictedAttitude && supportable && ((startTrack && !(params->liveStart && refID)) || (!refID && w < .001f))) return;
			if (params->piloted) {
				//a piloted box's ground lies within its step over the box's bottom, measured where the box stands at that point of the cast
				static const float kUpright[3] = {0, 0, 1};
				const float* up = params->rotation ? (const float*)params->rotation + 8 : kUpright;
				constexpr float kHk = FlightShell::kGameUnitsPerHavokPos;
				const float t = startTrack ? 0 : w;
				const float over = up[0] * (pt.pos[0] * kHk - params->driveOrigin.x - params->driveDirection.x * t)
					+ up[1] * (pt.pos[1] * kHk - params->driveOrigin.y - params->driveDirection.y * t)
					+ up[2] * (pt.pos[2] * kHk - params->driveOrigin.z - params->driveDirection.z * t) - params->driveMin.z;
				if (supportable && nz >= params->supportMinNormalZ && over <= params->stepLimit) return;
			} else if (supportable && nz >= params->supportMinNormalZ
				&& (!startTrack || w >= -.5f || params->driveMargin > 0 || params->predictedPose)) return;
		}

		//anything at the hull itself is either the crawl culprit or a filter gap,
		//name it inside the anomaly window
		if (!params->strictRecovery && ((startTrack && w < 0) || (!startTrack && w < 0.02f)) && AnomalyWindow())
			Log("FlightQuery: near-start hit track %u kind %u w %.4f layer %u group %04X "
				"motion %u refID %08X base %08X sup %d traffic %d",
				startTrack ? 1u : 0u, (UInt32)kind, w, layer, group, motionDiag,
				refID, baseID, supportable ? 1 : 0, traffic ? 1 : 0);
		if (startTrack) {
			if (params->strictRecovery && w < 0 && (!supportable || nz < params->supportMinNormalZ))
				rejectMask |= FlightShell::kReject_SteepNormal;
			//a shallow graze on support-grade geometry is ordinary contact the safety
			//response already brakes for. recovery is for real penetration or a wall
			//inside the shell, and clutter or ragdoll contact never qualifies
			if ((params->strictRecovery || params->driveSurface) ? w < 0 : (w < 0 && supportable
				&& (w < -0.5f || nz < params->supportMinNormalZ))) {
				if (!startOverlap || w < supportFrac) {
					startRefID = refID;
					startPoint = {pt.pos[0]*FlightShell::kGameUnitsPerHavokPos,pt.pos[1]*FlightShell::kGameUnitsPerHavokPos,pt.pos[2]*FlightShell::kGameUnitsPerHavokPos};
					supportFrac = w;	//deepest start contact carries the normal
					supportNormal[0] = nx;
					supportNormal[1] = ny;
					supportNormal[2] = nz;
				}
				startOverlap = true;
			}
		} else {
			if (!hasObstruction || w < obstructionFrac) {
				obstructionRefID = refID;
				obstructionPoint = {pt.pos[0]*FlightShell::kGameUnitsPerHavokPos,pt.pos[1]*FlightShell::kGameUnitsPerHavokPos,pt.pos[2]*FlightShell::kGameUnitsPerHavokPos};
				obstructionFrac = w;
				obstructionNormal[0] = nx;
				obstructionNormal[1] = ny;
				obstructionNormal[2] = nz;
			}
			hasObstruction = true;
			if (supportable) {
				if (nz >= params->supportMinNormalZ) {
					if (!hasSupport || w < supportFrac) {
						supportFrac = w;
						supportRefID = refID;
						supportPoint = {pt.pos[0]*FlightShell::kGameUnitsPerHavokPos,pt.pos[1]*FlightShell::kGameUnitsPerHavokPos,pt.pos[2]*FlightShell::kGameUnitsPerHavokPos};
						supportNormal[0] = nx;
						supportNormal[1] = ny;
						supportNormal[2] = nz;
					}
					hasSupport = true;
				} else {
					rejectMask |= FlightShell::kReject_SteepNormal;
				}
			}
			//support casts must see supports beyond nearer clutter, everything else
			//can prune past the nearest obstruction
			if (kind != FlightShell::kCastSupport && obstructionFrac < earlyOut)
				earlyOut = obstructionFrac;
		}
		if (traffic) {
			//nearest traffic carries the veto, its distance lets the planner
			//scope a below-shell veto to an altitude band
			if (!trafficVeto || w < trafficFrac) {
				trafficFrac = w < 0 ? 0 : w;
				trafficRefID = refID;
			}
			trafficVeto = true;
		}
	}

	bool Init(std::uint32_t mainThreadId)
	{
		s_mainThreadId = mainThreadId;
		LARGE_INTEGER freq;
		QueryPerformanceFrequency(&freq);
		s_qpcToMicros = freq.QuadPart ? 1000000.0 / (double)freq.QuadPart : 0;

		static const UInt8 kLinearCast[] = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0xA1, 0x5C, 0x83, 0x26 };
		static const UInt8 kCollidableCtor[] = { 0x8B, 0x44, 0x24, 0x04, 0x8A, 0x54, 0x24, 0x0C };
		static const UInt8 kFilterClear[] = { 0x89, 0x43, 0x1C };	//mov [ebx+1Ch], eax inside the ctor
		static const UInt8 kRootWalk[] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08 };
		static const UInt8 kBoxCtor[] = { 0xD9, 0x44, 0x24, 0x08, 0xB8, 0x01, 0x00, 0x00, 0x00 };

		bool cast = BytesMatch(kFunc_hkWorldLinearCast, kLinearCast, sizeof(kLinearCast));
		bool ctor = BytesMatch(kFunc_hkCollidableCtor, kCollidableCtor, sizeof(kCollidableCtor));
		bool clear = BytesMatch(kFunc_hkCollidableCtor + 0x2E, kFilterClear, sizeof(kFilterClear));
		bool walk = BytesMatch(Drivables::kFunc_CdBodyRoot, kRootWalk, sizeof(kRootWalk));
		bool box = BytesMatch(kFunc_hkBoxShapeCtor, kBoxCtor, sizeof(kBoxCtor));

		s_caps = 0;
		if (cast && ctor && clear && walk) s_caps |= kCapExactCast | kCapStartOverlapClassify;
		else Log("FlightQuery: probe failed (cast %d ctor %d clear %d walk %d), exact casts disabled",
			cast, ctor, clear, walk);
		if ((s_caps & kCapExactCast) && box) s_caps |= kCapEnvelopeCast;
		else if (!box) Log("FlightQuery: box ctor probe failed, envelope casts disabled");
		//kCapOccupantCast stays off, the mounted controller ghost filter construction
		//is unproven and unproven filters brake
		Log("FlightQuery: init thread %u, exact %d envelope %d startOverlap %d occupant 0",
			mainThreadId, (s_caps & kCapExactCast) != 0, (s_caps & kCapEnvelopeCast) != 0,
			(s_caps & kCapStartOverlapClassify) != 0);
		return s_caps != 0;
	}

	std::uint32_t Capabilities()
	{
		return s_caps;
	}

	bool ReadShapeAabb(TESObjectREFR* proxyRef, FlightShell::Vec3& outMin,
		FlightShell::Vec3& outMax, bool worldSpace, int listChild)
	{
		if (!(s_caps & kCapExactCast)) return false;
		if (GetCurrentThreadId() != s_mainThreadId) return false;
		UInt8* worldObj = nullptr;
		NiAVObject* sceneRoot = nullptr;
		UInt8* body = Drivables::HkResolveBody(proxyRef, &worldObj, &sceneRoot);
		if (!body) return false;
		void* shape = *(void**)(body + 0x10);
		if (!shape) return false;
		if (listChild >= 0) {
			//hkpListShape children sit at +0x18, 16 bytes each, count at +0x1C (0xcf5070, 0xcf5830)
			if (*(UInt32*)shape != kVtbl_hkpListShape || listChild >= *(SInt32*)((UInt8*)shape + 0x1C)) return false;
			shape = *(void**)(*(UInt8**)((UInt8*)shape + 0x18) + 16 * listChild);
			if (!shape) return false;
		}
		alignas(16) float ident[16] = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,0 };
		const float* transform = worldSpace ? (const float*)&((hkpRigidBody*)body)->motion.motionState.transform : ident;
		for (unsigned i = 0; i < 16; ++i) if (!_finite(transform[i])) return false;
		alignas(16) float aabb[8] = {};
		//shape vtbl+0x1C getAabb(transform, tolerance, out), the caster at 0xCFAFBC
		//makes the identical call to build its swept volume, min +0x00 max +0x10
		((void(__thiscall*)(void*, const float*, float, float*))
			(*(UInt32**)shape)[7])(shape, transform, 0, aabb);
		for (int i = 0; i < 8; i++)
			if (!_finite(aabb[i])) return false;
		constexpr float kHk = FlightShell::kGameUnitsPerHavokPos;
		outMin = { aabb[0] * kHk, aabb[1] * kHk, aabb[2] * kHk };
		outMax = { aabb[4] * kHk, aabb[5] * kHk, aabb[6] * kHk };
		return outMax.x > outMin.x && outMax.y > outMin.y && outMax.z > outMin.z;
	}

	bool ReadShapeCorners(TESObjectREFR* ref, FlightShell::Vec3 out[8])
	{
		FlightShell::Vec3 low, high;
		if (!ReadShapeAabb(ref, low, high)) return false;
		UInt8* worldObj = nullptr;
		NiAVObject* sceneRoot = nullptr;
		UInt8* body = Drivables::HkResolveBody(ref, &worldObj, &sceneRoot);
		if (!body) return false;
		//hkTransform, three rotation columns then the translation
		const float* t = (const float*)&((hkpRigidBody*)body)->motion.motionState.transform;
		for (unsigned i = 0; i < 16; ++i)
			if (!_finite(t[i])) return false;
		constexpr float kHk = FlightShell::kGameUnitsPerHavokPos;
		for (unsigned corner = 0; corner < 8; ++corner) {
			float x = corner & 1 ? high.x : low.x, y = corner & 2 ? high.y : low.y, z = corner & 4 ? high.z : low.z;
			out[corner] = {t[0] * x + t[4] * y + t[8] * z + t[12] * kHk, t[1] * x + t[5] * y + t[9] * z + t[13] * kHk,
				t[2] * x + t[6] * y + t[10] * z + t[14] * kHk};
		}
		return true;
	}

	unsigned LandingSurvey(TESObjectREFR* proxyRef, const LandingFootprint::Pose& pose,
		LandingFootprint::Result& out, const Params& params)
	{
		out = LandingFootprint::Result();
		if (!LandingFootprint::Valid(pose) || !(s_caps & kCapEnvelopeCast)) return 0;
		Params probe = params;
		probe.supportMinNormalZ = 0.1f;
		probe.envelopeHalfXY = LandingFootprint::kProbeHalfWidth * pose.scale;
		probe.envelopeMinZ = -LandingFootprint::kProbeHalfHeight * pose.scale;
		probe.envelopeMaxZ = -probe.envelopeMinZ;
		const float depth = LandingFootprint::kSurveyDepthGu * pose.scale;
		LandingFootprint::Sample samples[LandingFootprint::kWheelCount];
		unsigned issued = 0;
		for (unsigned i = 0; i < LandingFootprint::kWheelCount; i++) {
			FlightShell::Vec3 offset = LandingFootprint::WheelOffset(pose, i);
			FlightShell::CastRequest request;
			request.kind = FlightShell::kCastSupport;
			request.shape = FlightShell::kShapeYawEnvelope;
			request.startPos = { pose.position.x + offset.x, pose.position.y + offset.y,
				pose.position.z + offset.z + LandingFootprint::kProbeAboveGu * pose.scale };
			request.endPos = request.startPos;
			request.endPos.z -= depth;
			FlightShell::CastResult result;
			Execute(proxyRef, request, result, probe);
			issued++;
			samples[i] = LandingFootprint::Classify(result, request.startPos.z, depth, pose.scale);
		}
		out = LandingFootprint::Evaluate(pose, samples);
		return issued;
	}

	//the caching shape phantom a creature's character controller moves it by, a world object as a rigid body is. null for anything else
	static UInt8* ControllerPhantom(TESObjectREFR* ref)
	{
		if (!ref || !ref->IsActor()) return nullptr;
		BaseProcess* process = static_cast<Actor*>(ref)->baseProcess;
		bhkCharacterController* controller = process ? process->GetCharacterController() : nullptr;
		auto* proxy = controller ? static_cast<hkpCharacterProxy*>(controller->refObject) : nullptr;
		UInt8* phantom = proxy ? (UInt8*)proxy->shapePhantom : nullptr;
		//+0x28 collision type, 2 = phantom
		return phantom && *(UInt32*)phantom == kVtbl_hkpCachingShapePhantom && *(UInt8*)(phantom + 0x28) == 2 ? phantom : nullptr;
	}

	static bool ValidCastRotation(const float* m)
	{
		for (unsigned a = 0; a < 3; ++a) {
			for (unsigned i = 0; i < 4; ++i)
				if (!std::isfinite(m[a * 4 + i])) return false;
			for (unsigned b = a; b < 3; ++b) {
				float dot = 0;
				for (unsigned i = 0; i < 3; ++i) dot += m[a * 4 + i] * m[b * 4 + i];
				if (fabsf(dot - (a == b ? 1.0f : 0.0f)) > 0.001f) return false;
			}
		}
		float determinant = (m[1] * m[6] - m[2] * m[5]) * m[8]
			+ (m[2] * m[4] - m[0] * m[6]) * m[9]
			+ (m[0] * m[5] - m[1] * m[4]) * m[10];
		return determinant > 0.999f;
	}

	bool Execute(TESObjectREFR* proxyRef, const FlightShell::CastRequest& req,
		FlightShell::CastResult& out, const Params& params)
	{
		out = FlightShell::CastResult();
		bool boundedEnvelope = req.shape == FlightShell::kShapeBoundedEnvelope;
		bool envelope = req.shape == FlightShell::kShapeYawEnvelope || boundedEnvelope;
		bool driveEnvelope = req.shape == FlightShell::kShapeDriveEnvelope;
		out.stage = FlightShell::kQueryDriveBounds;
		if (driveEnvelope && (!params.driveSurface || !(s_caps & kCapEnvelopeCast)
			|| !std::isfinite(params.driveMargin) || params.driveMargin<0 || params.driveMargin>100)) return false;
		out.stage = FlightShell::kQueryRotation;
		if (params.rotation && (envelope || req.useLiveOrientation
			|| !ValidCastRotation((const float*)params.rotation))) return false;
		out.stage = FlightShell::kQueryCapability;
		if (req.kind == FlightShell::kCastOccupant) {
			if (AnomalyWindow()) Log("FlightQuery: occupant cast refused, occupant filter unproven");
			return false;
		}
		if (envelope) {
			if (!(s_caps & kCapEnvelopeCast)) return false;
			if (!boundedEnvelope && (params.envelopeHalfXY <= 0 || params.envelopeMaxZ <= params.envelopeMinZ)) {
				if (AnomalyWindow()) Log("FlightQuery: envelope cast without proven bounds refused");
				return false;
			}
		} else if (!(s_caps & kCapExactCast)) {
			return false;
		}
		if (req.kind == FlightShell::kCastOverlapVerify && !(s_caps & kCapStartOverlapClassify))
			return false;
		if (params.recoveryEscape && (!params.strictRecovery || envelope || driveEnvelope
			|| req.kind != FlightShell::kCastRouteSegment || !(s_caps & kCapStartOverlapClassify))) return false;
		out.stage = FlightShell::kQueryThread;
		if (GetCurrentThreadId() != s_mainThreadId) {
			if (AnomalyWindow()) Log("FlightQuery: cast off the main thread refused");
			return false;
		}
		out.stage = FlightShell::kQueryEndpoints;
		if (!_finite(req.startPos.x) || !_finite(req.startPos.y) || !_finite(req.startPos.z)
			|| !_finite(req.endPos.x) || !_finite(req.endPos.y) || !_finite(req.endPos.z)
			|| !_finite(req.yaw))
			return false;

		LARGE_INTEGER t0;
		QueryPerformanceCounter(&t0);

		UInt8* worldObj = nullptr;
		NiAVObject* sceneRoot = nullptr;
		out.stage = FlightShell::kQueryBody;
		//a controller's phantom carries its world and filter where a rigid body does, it has no pose of its own to sweep in
		UInt8* phantom = params.characterController ? ControllerPhantom(proxyRef) : nullptr;
		if (params.characterController && (!phantom || !driveEnvelope || !params.rotation || req.useLiveOrientation)) return false;
		UInt8* body = phantom ? phantom : Drivables::HkResolveBody(proxyRef, &worldObj, &sceneRoot);
		if (!body) return false;
		out.stage = FlightShell::kQueryWorld;
		void* world = *(void**)(body + 0x08);	//hkpWorldObject world
		if (!world) return false;
		out.stage = FlightShell::kQueryMotion;
		UInt8 motionType = phantom ? 0 : *(UInt8*)(body + 0xE8);
		bool dynamicMotion = motionType == hkpMotion::kMotionType_Dynamic
			|| motionType == hkpMotion::kMotionType_Sphere
			|| motionType == hkpMotion::kMotionType_Box
			|| motionType == hkpMotion::kMotionType_ThinBox;
		//parked hulls have group zero; the ref id excludes their own cast hit
		bool parkedRighting = params.parkedRighting && params.strictRecovery && params.rotation
			&& (dynamicMotion || motionType == hkpMotion::kMotionType_KeyframedRigid)
			&& proxyRef && params.excludeRefID[0] == proxyRef->refID;
		if (!dynamicMotion && !parkedRighting && !phantom) {
			if (AnomalyWindow()) Log("FlightQuery: live body motion type %u refused", motionType);
			return false;
		}
		const float* liveXform = (const float*)(body + 0xF0);	//motion state transform
		out.stage = FlightShell::kQueryLiveTransform;
		for (int i = 0; !phantom && i < 16; i++)
			if (!_finite(liveXform[i])) return false;
		out.stage = FlightShell::kQueryFilter;
		UInt32 liveFilter = *(UInt32*)(body + 0x2C);
		UInt16 group = (UInt16)(liveFilter >> 16);
		//a zero group filter collides with everything including this hull, a road sweep still drops its own hull by ref
		if (!group && !parkedRighting && !(params.driveSurface && proxyRef)) {
			if (AnomalyWindow()) Log("FlightQuery: live body has no collision group, self exclusion impossible");
			return false;
		}

		constexpr float kHk = FlightShell::kGameUnitsPerHavokPos;
		alignas(16) float xform[16];
		alignas(16) UInt8 boxMem[0x30];
		void* shape = nullptr;
		float centreZ = 0;
		float centreX = 0, centreY = 0;
		if (envelope) {
			centreZ = 0.5f * (params.envelopeMaxZ + params.envelopeMinZ);
			alignas(16) float half[4] = {
				params.envelopeHalfXY / kHk,
				params.envelopeHalfXY / kHk,
				0.5f * (params.envelopeMaxZ - params.envelopeMinZ) / kHk,
				0
			};
			if (boundedEnvelope) {
				const auto& lo = req.envelopeMin;
				const auto& hi = req.envelopeMax;
				if (!std::isfinite(lo.x) || !std::isfinite(lo.y) || !std::isfinite(lo.z)
					|| !std::isfinite(hi.x) || !std::isfinite(hi.y) || !std::isfinite(hi.z)
					|| hi.x <= lo.x || hi.y <= lo.y || hi.z <= lo.z) return false;
				half[0] = (hi.x - lo.x) * .5f / kHk;
				half[1] = (hi.y - lo.y) * .5f / kHk;
				half[2] = (hi.z - lo.z) * .5f / kHk;
				centreX = (hi.x + lo.x) * .5f;
				centreY = (hi.y + lo.y) * .5f;
				centreZ = (hi.z + lo.z) * .5f;
			}
			//0xc9ddb0 constructs in place, ecx box, half/radius stack args, retn 8
			ThisCall(kFunc_hkBoxShapeCtor, boxMem, half, LandingFootprint::kProbeRadiusHk);
			*(UInt16*)(boxMem + 0x04) = 0;	//memSizeAndFlags 0 marks a never freed object
			shape = boxMem;
			memset(xform, 0, 0x30);
			xform[0] = xform[5] = xform[10] = 1.0f;
		} else {
			out.stage = FlightShell::kQueryShape;
			shape = *(void**)(body + 0x10);	//live cdBody shape
			if (!shape) return false;
			if (req.listChild >= 0) {
				//hkpListShape children sit at +0x18, 16 bytes each, count at +0x1C (0xcf5070, 0xcf5830)
				void* child = *(UInt32*)shape == kVtbl_hkpListShape && req.listChild < *(SInt32*)((UInt8*)shape + 0x1C)
					? *(void**)(*(UInt8**)((UInt8*)shape + 0x18) + 16 * req.listChild)
					: nullptr;
				if (child) shape = child;
				else if (AnomalyWindow()) Log("FlightQuery: list child %d missing, the whole hull casts", (int)req.listChild);
			}
			if (req.useLiveOrientation) {
				memcpy(xform, liveXform, 0x30);
			} else if (params.rotation) {
				memcpy(xform, params.rotation, sizeof(*params.rotation));
			} else {
				NiMatrix33 rot;
				ThisCall(Drivables::kAddr_MakeZRotation, &rot, req.yaw);
				//ni row i becomes hk vec4 row i with w zeroed, same mapping as the
				//engine's own hkMatrix3x4 converter
				const float* m = (const float*)&rot;
				for (int r = 0; r < 3; r++) {
					xform[r * 4 + 0] = m[r * 3 + 0];
					xform[r * 4 + 1] = m[r * 3 + 1];
					xform[r * 4 + 2] = m[r * 3 + 2];
					xform[r * 4 + 3] = 0;
				}
			}
		}
		if (driveEnvelope) {
			out.stage = FlightShell::kQueryEnvelopeBounds;
			const float* lo=&params.driveMin.x; const float* hi=&params.driveMax.x;
			alignas(16) float half[4]{}; float centre[3];
			for (unsigned axis=0;axis<3;++axis) {
				if (!std::isfinite(lo[axis]) || !std::isfinite(hi[axis]) || hi[axis]<=lo[axis]) return false;
				half[axis]=((hi[axis]-lo[axis])*.5f+(axis<2?params.driveMargin:0))/kHk;
				centre[axis]=(hi[axis]+lo[axis])*.5f;
			}
			ThisCall(kFunc_hkBoxShapeCtor,boxMem,half,LandingFootprint::kProbeRadiusHk);
			*(UInt16*)(boxMem+0x04)=0;
			shape=boxMem;
			centreX=xform[0]*centre[0]+xform[4]*centre[1]+xform[8]*centre[2];
			centreY=xform[1]*centre[0]+xform[5]*centre[1]+xform[9]*centre[2];
			centreZ=xform[2]*centre[0]+xform[6]*centre[1]+xform[10]*centre[2];
		}
		xform[12] = (req.startPos.x + centreX) / kHk;
		xform[13] = (req.startPos.y + centreY) / kHk;
		xform[14] = (req.startPos.z + centreZ) / kHk;
		xform[15] = 0;

		HkLinearCastInput input;
		input.to[0] = (req.endPos.x + centreX) / kHk;
		input.to[1] = (req.endPos.y + centreY) / kHk;
		input.to[2] = (req.endPos.z + centreZ) / kHk;
		input.to[3] = 0;
		input.maxExtraPenetration = FLT_EPSILON;
		input.startPointTolerance = req.kind == FlightShell::kCastOverlapVerify ? 0.01f : FLT_EPSILON;
		float dx = input.to[0] - xform[12];
		float dy = input.to[1] - xform[13];
		float dz = input.to[2] - xform[14];
		if (dx * dx + dy * dy + dz * dz < 1.0e-8f)
			input.to[2] += 0.001f;	//a zero length path never normalises cleanly

		alignas(16) UInt8 collidable[0x50];
		ThisCall(kFunc_hkCollidableCtor, collidable, shape, xform, (char)0);
		*(UInt32*)(collidable + 0x1C) = liveFilter;	//ctor zeroes the filter at +0x1C, copy the live one after

		UInt32 selfRefID = proxyRef ? proxyRef->refID : 0;
		Params contactParams;
		const Params* collectorParams = &params;
		if (params.hoverContact || params.recoveryEscape) {
			contactParams = params;
			float length = std::sqrt(dx*dx + dy*dy + dz*dz);
			contactParams.hoverDirection = length > 1.0e-6f
				? FlightShell::Vec3{dx/length, dy/length, dz/length} : FlightShell::Vec3{};
			if (params.recoveryEscape) {
				if (length <= 1.0e-6f) return false;
				contactParams.recoveryDirection = {dx/length, dy/length, dz/length};
			}
			collectorParams = &contactParams;
		}
		if (params.piloted && !phantom && params.looseRatio > 0) {
			//a piloted hull bats aside what is under its share of its own havok mass, +0x1AC the inverse of that
			if (collectorParams != &contactParams) contactParams = params;
			contactParams.looseLimit = LooseBody::Limit(*(const float*)(body + 0x1AC), params.looseRatio);
			collectorParams = &contactParams;
		}
		FixedCollector castCol, startCol;
		castCol.Prepare(req.kind, false, collectorParams, collidable, group, selfRefID);
		FixedCollector* startPtr = nullptr;
		if (s_caps & kCapStartOverlapClassify) {
			startCol.Prepare(req.kind, true, collectorParams, collidable, group, selfRefID);
			startPtr = &startCol;
		}
		if (phantom) {
			//the rider is the first excluded ref, its own controller rides in the saddle
			TESForm* form = params.excludeRefID[0] ? Drivables::LookupForm(params.excludeRefID[0]) : nullptr;
			UInt8* rider = form && form->GetIsReference() ? ControllerPhantom(static_cast<TESObjectREFR*>(form)) : nullptr;
			castCol.own[0] = startCol.own[0] = phantom + 0x10;
			castCol.own[1] = startCol.own[1] = rider ? rider + 0x10 : nullptr;
		}
		ThisCall(kFunc_hkWorldLinearCast, world, (void*)collidable, &input, &castCol, startPtr);

		out.valid = true;
		out.stage = FlightShell::kQueryComplete;
		out.hasObstruction = castCol.hasObstruction;
		out.obstructionRefID = castCol.obstructionRefID;
		out.obstructionPoint = castCol.obstructionPoint;
		if (castCol.hasObstruction) {
			out.obstructionFraction = castCol.obstructionFrac;
			out.obstructionNormal.x = castCol.obstructionNormal[0];
			out.obstructionNormal.y = castCol.obstructionNormal[1];
			out.obstructionNormal.z = castCol.obstructionNormal[2];
		}
		out.hasSupport = castCol.hasSupport;
		out.supportRefID = castCol.supportRefID;
		out.supportPoint = castCol.supportPoint;
		if (castCol.hasSupport) {
			out.supportFraction = castCol.supportFrac;
			out.supportNormal.x = castCol.supportNormal[0];
			out.supportNormal.y = castCol.supportNormal[1];
			out.supportNormal.z = castCol.supportNormal[2];
		}
		out.trafficVeto = castCol.trafficVeto || (startPtr && startCol.trafficVeto);
		out.trafficRefID = castCol.trafficVeto ? castCol.trafficRefID
			: (startPtr ? startCol.trafficRefID : 0);
		out.trafficFraction = castCol.trafficVeto ? castCol.trafficFrac
			: (startPtr && startCol.trafficVeto ? 0.0f : 1.0f);
		out.startOverlap = startPtr && startCol.startOverlap;
		out.startRefID = startPtr ? startCol.startRefID : 0;
		out.startPoint = startPtr ? startCol.startPoint : FlightShell::Vec3{};
		if (out.startOverlap) {
			out.startNormal.x = startCol.supportNormal[0];
			out.startNormal.y = startCol.supportNormal[1];
			out.startNormal.z = startCol.supportNormal[2];
		}
		out.hitCount = castCol.hitCount + (startPtr ? startCol.hitCount : 0);
		out.rejectMask = castCol.rejectMask | (startPtr ? startCol.rejectMask : 0);
		out.layerMask = castCol.layerMask | (startPtr ? startCol.layerMask : 0);
		if (params.hoverContact && (out.rejectMask
			& (FlightShell::kReject_NonFinite | FlightShell::kReject_OutOfRange))) out.valid = false;

		LARGE_INTEGER t1;
		QueryPerformanceCounter(&t1);
		out.queryMicros = (float)((double)(t1.QuadPart - t0.QuadPart) * s_qpcToMicros);

		castCol.selfCollidable = nullptr;
		castCol.params = nullptr;
		startCol.selfCollidable = nullptr;
		startCol.params = nullptr;
		return out.valid;
	}
}
