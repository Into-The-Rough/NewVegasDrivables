#include "nvse/GameAPI.h"
#include "VehicleProfiles.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/Log.h"
#include "drivables/MotorcycleParking.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/TyreHitSelection.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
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
#include "drivables/ParkedVehicles.h"
#include "drivables/OneBody.h"
#include "drivables/Tyres.h"
#include "drivables/PuncturedTyre.h"
#include "dynamics/TyreDeformation.h"
#include "nvse/PluginAPI.h"

namespace Drivables
{
	constexpr UInt32 kVtbl_BGSDecalNode = 0x1023734;
	constexpr UInt32 kSize_BGSDecalNode = 0xB4;
	constexpr UInt32 kFormID_TyreSkidTextureSetLow = 0x00000B20;
	constexpr UInt32 kFormID_TyreChurnTextureSetLow = 0x00000B4F;
	//fraction of an atlas quadrant the sharp stripe covers, decal width is tyre width over this
	constexpr float kSkidAtlasFill = 0.80f;
	constexpr float kSkidFullScrubSpeed = 6.0f;
	constexpr float kSkidBurnoutBloom = 0.30f;
	constexpr float kSkidStampDwell = 0.40f;
	constexpr float kSkidStampHalfLength = 0.30f;
	constexpr float kSkidWidthFloor = 4.0f;
	constexpr float kSkidWidthCeiling = 80.0f;
	constexpr float kSkidRubberShadeLight = 0.55f;
	constexpr float kSkidRubberShadeDark = 0.10f;
	constexpr float kSkidChurnShadeLight = 0.95f;
	constexpr float kSkidChurnShadeDark = 0.50f;
	//vertices at or beyond this share of the wheel radius are the tread ring
	constexpr float kSkidTreadBand = 0.85f;
	constexpr UInt32 kSkidTreadAttempts = 30;

	struct TreadWidths
	{
		float width[2] = {};
		UInt32 attempts = 0;
		bool done = false;
	};
	static std::map<UInt32, TreadWidths> s_treadWidths;
	std::map<UInt32, UInt8> s_tyreStateMap;
	std::map<UInt32, UInt8> s_tyreLeakMap;
	std::map<UInt32, TyreVisualBase> s_tyreVisualBase;

	struct DeflateJob { UInt32 refID = 0; UInt8 wheel = 0; float t = 0; bool leak = false; };
	static DeflateJob s_deflateJobs[4];
	UInt32 s_tyreDbgDump = 0;

	void QueueDeflateJob(UInt32 refID, UInt8 wheelNameIdx, bool leak)
	{
		for (auto& j : s_deflateJobs)
			if (!j.refID) { j.refID = refID; j.wheel = wheelNameIdx; j.t = 0; j.leak = leak; return; }
	}

	bool DeflateJobActive(UInt32 refID)
	{
		for (auto& j : s_deflateJobs)
			if (j.refID == refID) return true;
		return false;
	}

	void CancelDeflateJobs(UInt32 refID)
	{
		for (auto& j : s_deflateJobs)
			if (j.refID == refID) j = DeflateJob();
	}
	static BGSTextureSet* s_skidTextureSet = nullptr;
	static BGSTextureSet* s_churnTextureSet = nullptr;
	static UInt32 s_skidDebugEmits = 0;
	static UInt32 s_skidDebugTargetMisses = 0;
	static UInt32 s_skidDebugPicks = 0;

	void TryPopTyre(float chance)
	{
		if (!s_cfg.tyrePop || chance <= 0) return;
		static UInt32 rng = 0x2F6E2B1;
		rng = rng * 1664525 + 1013904223;
		if (((rng >> 8) & 0xFFFF) / 65535.0f > chance) return;
		UInt8 candidates[6];
		UInt8 n = 0;
		UInt8 wheels = s_cfg.tandemRear ? 6 : 4;
		for (UInt8 w = 0; w < wheels; w++)
			if (!(s_tyrePopped & (1 << w))) candidates[n++] = w;
		if (!n) return;
		rng = rng * 1664525 + 1013904223;
		UInt8 w = candidates[(rng >> 8) % n];
		s_tyrePopped |= 1 << w;
		PlayVehicleSound(s_cfg.sndTyrePop);
		SpawnSmokeEffect(ResolveVehicleRef());
		CornerMessage("A tyre has blown out.");
		Log("tyre: popped w%u (mask %X, chance %.2f)", w, s_tyrePopped, chance);
	}

	static bool s_fxDbg = false;
	void SpawnSmokeEffect(TESObjectREFR* target)
	{
		if (!target || !target->parentCell) return;
		TESForm* base = LookupForm(kForm_GrenadeGasExplosion);
		TESObjectREFR* fx = nullptr;
		if (base && base->typeID == kFormType_BGSExplosion)
			fx = ((TESObjectREFR*(__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float))kAddr_PlaceAtMe)(target, base, 1, 0, 0, 0);
		if (!s_fxDbg) { s_fxDbg = true; Log("fx: placed smoke %d form %08X", fx ? 1 : 0, kForm_GrenadeGasExplosion); }
	}

	void ResetSkidMarks()
	{
		SkidMarks::Reset(s_skidTracks, 6);
		s_skidCredit = 2.0f;
		s_skidNextTrack = 0;
		s_skidVariantRun = 0;
		s_skidDebugEmits = 0;
		s_skidDebugTargetMisses = 0;
		s_skidDebugPicks = 0;
	}

	void ResolveSkidTextureSet()
	{
		s_skidTextureSet = nullptr;
		s_churnTextureSet = nullptr;
		DataHandler* data = DataHandler::GetSingleton();
		UInt8 modIndex = 0xFF;
		//xnvse keeps this method body in GameData.cpp, which this plugin does not link
		if (data)
			for (UInt32 i = 0; i < data->modList.loadedModCount; i++) {
				ModInfo* mod = data->modList.loadedMods[i];
				if (mod && !_stricmp(mod->name, "New Vegas Drivables.esm")) {
					modIndex = mod->modIndex;
					break;
				}
			}
		TESForm* skidForm = modIndex == 0xFF ? nullptr
			: LookupForm(((UInt32)modIndex << 24) | kFormID_TyreSkidTextureSetLow);
		TESForm* churnForm = modIndex == 0xFF ? nullptr
			: LookupForm(((UInt32)modIndex << 24) | kFormID_TyreChurnTextureSetLow);
		if (skidForm && skidForm->typeID == kFormType_BGSTextureSet)
			s_skidTextureSet = (BGSTextureSet*)skidForm;
		if (churnForm && churnForm->typeID == kFormType_BGSTextureSet)
			s_churnTextureSet = (BGSTextureSet*)churnForm;
		Log("skid: texture sets rubber/churn %s/%s (%08X/%08X)",
			s_skidTextureSet ? "ready" : "missing",
			s_churnTextureSet ? "ready" : "missing",
			skidForm ? skidForm->refID : 0, churnForm ? churnForm->refID : 0);
	}
	static bool HasDecalNode(NiNode* parent);
	static NiAVObject* GroundDecalTarget(UInt8* worldBody, float x, float y, float z);

	static float SkidDecalRotation(NiAVObject* target, const SkidMarks::Segment& segment,
		NiVector3* localDirection = nullptr)
	{
		NiVector3 worldDirection = {
			segment.end.x - segment.start.x,
			segment.end.y - segment.start.y,
			segment.end.z - segment.start.z
		};
		NiVector3 local = WorldDeltaToLocal(target, worldDirection);
		NiVector3 localNormal = WorldDeltaToLocal(target, { 0, 0, 1.0f });
		NiMatrix33 tangent;
		CdeclCall<NiMatrix33*>(0xC4B600, &tangent,
			localNormal.x, localNormal.y, localNormal.z);
		float widthComponent = tangent.cr[0][0] * local.x
			+ tangent.cr[0][1] * local.y + tangent.cr[0][2] * local.z;
		float heightComponent = tangent.cr[1][0] * local.x
			+ tangent.cr[1][1] * local.y + tangent.cr[1][2] * local.z;
		if (localDirection) *localDirection = local;
		return SkidMarks::RotationInFrame(widthComponent, heightComponent);
	}

	static void EmitSkidDecal(TESObjectCELL* cell, NiAVObject* target,
		BGSTextureSet* textureSet, const SkidMarks::Segment& segment,
		float width, float rotation, UInt8 quadrant, float shade)
	{
		if (!cell || !target || !textureSet) return;
		Decal decal;
		ThisCall<void>(0x4A37B0, &decal);
		decal.worldPos.x = (segment.start.x + segment.end.x) * 0.5f;
		decal.worldPos.y = (segment.start.y + segment.end.y) * 0.5f;
		decal.worldPos.z = (segment.start.z + segment.end.z) * 0.5f + 2.0f;
		decal.rotation.x = 0;
		decal.rotation.y = 0;
		decal.rotation.z = 1.0f;
		decal.point18.x = 0;
		decal.point18.y = 0;
		decal.point18.z = 1.0f;
		decal.actor = nullptr;
		decal.node = (BSFadeNode*)target;
		decal.textureSet = textureSet;
		decal.width = width;
		decal.height = segment.length + 28.0f;
		decal.depth = 96.0f;
		decal.rng44 = rotation;
		decal.parentCell = cell;
		decal.specular = 0;
		decal.epsilon = 180.0f;
		decal.placementRadius = 0;
		decal.vertexColor = NiColor(shade, shade, shade);
		decal.whichUVQuadrant = quadrant;
		decal.isAlphaTest = 1;
		decal.alphaBlend = 1;
		if (DecalManager* manager = DecalManager::GetSingleton())
			manager->AddGeometryDecal(&decal, Decal::kDecalType_Simple, false);
	}

	static void GatherTread(NiAVObject* object, const NiVector3& centre, const NiVector3& axle,
		float& maxRadial, std::vector<float>& axial, std::vector<float>& radial)
	{
		if (!object) return;
		if (NiNode* node = object->GetNiNode()) {
			for (auto child = node->m_children.Begin(); child; ++child)
				GatherTread(*child, centre, axle, maxRadial, axial, radial);
			return;
		}
		if (!object->GetTriShape() && !object->GetTriStrips()) return;
		NiGeometry* geometry = (NiGeometry*)object;
		NiGeometryData* data = geometry->geometryData;
		if (!data || !data->vertices || !data->numVertices || geometry->skinInstance) return;
		const float* m = &geometry->WorldRotate().cr[0][0];
		float scale = geometry->m_transformWorld.scale;
		const NiVector3& origin = geometry->WorldTranslate();
		for (UInt16 i = 0; i < data->numVertices; i++) {
			const NiVector3& v = data->vertices[i];
			float wx = origin.x + scale * (m[0] * v.x + m[1] * v.y + m[2] * v.z) - centre.x;
			float wy = origin.y + scale * (m[3] * v.x + m[4] * v.y + m[5] * v.z) - centre.y;
			float wz = origin.z + scale * (m[6] * v.x + m[7] * v.y + m[8] * v.z) - centre.z;
			float a = wx * axle.x + wy * axle.y + wz * axle.z;
			float rx = wx - a * axle.x, ry = wy - a * axle.y, rz = wz - a * axle.z;
			float r = sqrtf(rx * rx + ry * ry + rz * rz);
			if (!std::isfinite(a) || !std::isfinite(r)) continue;
			axial.push_back(a);
			radial.push_back(r);
			if (r > maxRadial) maxRadial = r;
		}
	}

	static float MeasureTreadWidth(NiAVObject* wheel, float radius)
	{
		if (!wheel || radius <= 0) return 0;
		const float* m = &wheel->WorldRotate().cr[0][0];
		NiVector3 axle = { m[1], m[4], m[7] };
		float length = sqrtf(axle.x * axle.x + axle.y * axle.y + axle.z * axle.z);
		if (!std::isfinite(length) || length < 1e-4f) return 0;
		axle.x /= length; axle.y /= length; axle.z /= length;
		std::vector<float> axial, radial;
		float maxRadial = 0;
		GatherTread(wheel, wheel->WorldTranslate(), axle, maxRadial, axial, radial);
		if (axial.empty() || maxRadial < radius * 0.5f || maxRadial > radius * 1.6f) return 0;
		float low = FLT_MAX, high = -FLT_MAX;
		for (size_t i = 0; i < axial.size(); i++) {
			if (radial[i] < maxRadial * kSkidTreadBand) continue;
			if (axial[i] < low) low = axial[i];
			if (axial[i] > high) high = axial[i];
		}
		float width = high - low;
		if (!(width > 0) || width > radius * 1.5f) return 0;
		return width;
	}

	static float TreadWidth(TESObjectREFR* veh, const Config& c, bool rear)
	{
		float authored = 2.0f * (rear ? c.wheelHalfWidthR : c.wheelHalfWidthF);
		if (authored > 0) return authored;
		UInt32 profileID = OneBody::ProfileFormForRef(veh);
		if (!profileID && veh->baseForm) profileID = veh->baseForm->refID;
		TreadWidths& tread = s_treadWidths[profileID];
		if (!tread.done && tread.attempts < kSkidTreadAttempts) {
			tread.attempts++;
			if (UInt8* root = GetVehicleNode(veh)) {
				float front = MeasureTreadWidth((NiAVObject*)FindWheelNode(root, kWheelNames6[0]), c.wheelRadF);
				if (front <= 0)
					front = MeasureTreadWidth((NiAVObject*)FindWheelNode(root, kWheelNames6[1]), c.wheelRadF);
				float back = MeasureTreadWidth((NiAVObject*)FindWheelNode(root, kWheelNames6[2]), c.wheelRadR);
				if (back <= 0)
					back = MeasureTreadWidth((NiAVObject*)FindWheelNode(root, kWheelNames6[3]), c.wheelRadR);
				if (front > 0 || back > 0) {
					tread.width[0] = front;
					tread.width[1] = back;
					tread.done = true;
					Log("skid: tread widths F %.1f R %.1f measured for %08X", front, back, profileID);
				}
			}
		}
		float measured = tread.width[rear ? 1 : 0];
		if (measured <= 0) measured = tread.width[rear ? 0 : 1];
		if (measured > 0) return measured;
		float radius = rear ? c.wheelRadR : c.wheelRadF;
		return radius * (c.bicycle ? 0.16f : 0.34f);
	}

	struct SkidContact
	{
		SkidMarks::Point point;
		UInt8* worldBody = nullptr;
		UInt8 patch = 0;
		float support = 0;
		int material = -1;
	};

	void UpdateSkidMarks(TESObjectREFR* veh, const Config& c, float dt,
		UInt8* const* groundBody, UInt8* const* tandemBody,
		const int* tandemMaterial)
	{
		if (!UsesTyreSurfaceFx(c) || !veh || !veh->parentCell || !s_skidTextureSet) {
			ResetSkidMarks();
			return;
		}
		float front = EffectiveDynamicsFrontDistance(c);
		float rear = EffectiveDynamicsRearDistance(c);
		float halfTrack = c.bicycle ? 0
			: EffectiveDynamicsHalfTrack(c);
		float sh = sinf(s_fAlpha), ch = cosf(s_fAlpha);
		SkidContact contacts[6];
		int count = 0;
		auto addContact = [&](UInt8 patch, float forward, float lateral, float ground,
			float support, UInt8* worldBody, int material) {
			SkidContact& contact = contacts[count++];
			contact.point.x = veh->position.x + sh * forward + ch * lateral;
			contact.point.y = veh->position.y + ch * forward - sh * lateral;
			contact.point.z = ground;
			contact.worldBody = worldBody;
			contact.patch = patch;
			contact.support = support;
			contact.material = material;
		};
		if (c.bicycle) {
			addContact(0, front, 0, s_cur->springs.fGndZ[0], s_cur->springs.fWheelSupport[0], groundBody[0],
				s_cur->wheelSurfaceRuntime.wheelMaterial[0]);
			addContact(2, -rear, 0, s_cur->springs.fGndZ[2], s_cur->springs.fWheelSupport[2], groundBody[2],
				s_cur->wheelSurfaceRuntime.wheelMaterial[2]);
		}
		else if (c.tandemRear) {
			addContact(0, front, -halfTrack, s_cur->springs.fGndZ[0], s_cur->springs.fWheelSupport[0],
				groundBody[0], s_cur->wheelSurfaceRuntime.wheelMaterial[0]);
			addContact(1, front, halfTrack, s_cur->springs.fGndZ[1], s_cur->springs.fWheelSupport[1],
				groundBody[1], s_cur->wheelSurfaceRuntime.wheelMaterial[1]);
			addContact(2, c.probeRearX, -halfTrack, s_tandemGndZ[0],
				s_cur->springs.tandemWheelSupport[0], tandemBody[0], tandemMaterial[0]);
			addContact(3, c.probeRearX, halfTrack, s_tandemGndZ[1],
				s_cur->springs.tandemWheelSupport[1], tandemBody[1], tandemMaterial[1]);
			addContact(2, c.probeRear2X, -halfTrack, s_tandemGndZ[2],
				s_cur->springs.tandemWheelSupport[2], tandemBody[2], tandemMaterial[2]);
			addContact(3, c.probeRear2X, halfTrack, s_tandemGndZ[3],
				s_cur->springs.tandemWheelSupport[3], tandemBody[3], tandemMaterial[3]);
		}
		else {
			addContact(0, front, -halfTrack, s_cur->springs.fGndZ[0], s_cur->springs.fWheelSupport[0],
				groundBody[0], s_cur->wheelSurfaceRuntime.wheelMaterial[0]);
			addContact(1, front, halfTrack, s_cur->springs.fGndZ[1], s_cur->springs.fWheelSupport[1],
				groundBody[1], s_cur->wheelSurfaceRuntime.wheelMaterial[1]);
			addContact(2, -rear, -halfTrack, s_cur->springs.fGndZ[2], s_cur->springs.fWheelSupport[2],
				groundBody[2], s_cur->wheelSurfaceRuntime.wheelMaterial[2]);
			addContact(3, -rear, halfTrack, s_cur->springs.fGndZ[3], s_cur->springs.fWheelSupport[3],
				groundBody[3], s_cur->wheelSurfaceRuntime.wheelMaterial[3]);
		}
		if (dt > 0 && DrivingDynamics::Finite(dt)) {
			s_skidCredit += dt * 16.0f;
			if (s_skidCredit > 2.0f) s_skidCredit = 2.0f;
		}
		int emitted = 0;
		UInt8 start = count ? s_skidNextTrack % count : 0;
		bool runActive = false;
		for (int i = 0; i < count; i++)
			if (s_skidTracks[i].active) { runActive = true; break; }
		bool beganRun = false;
		for (int i = 0; i < count; i++) {
			int trackIndex = (start + i) % count;
			const SkidContact& contact = contacts[trackIndex];
			SkidMarks::Track& skidTrack = s_skidTracks[trackIndex];
			const ContactPatch& patch = s_dynamics.patch[contact.patch];
			float slipLong = fabsf(patch.slipRatio);
			float slipLat = fabsf(patch.slipAngle);
			SkidMarks::MarkKind markKind = SkidMarks::SelectMarkKind(
				contact.material >= 0, contact.material == kHavokWater,
				SoilMaterial(contact.material),
				s_cur->wheelSurfaceRuntime.wheelSurface[contact.patch]);
			bool marking = patch.supported && contact.support > 0.20f
				&& markKind != SkidMarks::kNoMark
				&& (slipLong > 0.12f
					|| (slipLat > 0.10f && fabsf(patch.velocityLong) > 3.0f));
			if (marking && skidTrack.active && skidTrack.kind != markKind)
				skidTrack = SkidMarks::Track();
			if (marking && !skidTrack.active) {
				if (!runActive && !beganRun) {
					s_skidVariantRun++;
					beganRun = true;
				}
				skidTrack.quadrant = SkidMarks::SelectVariant(c.bicycle != 0,
					c.motorcycle != 0, slipLong, slipLat, veh->refID ^ s_skidVariantRun);
			}
			BGSTextureSet* textureSet = markKind == SkidMarks::kChurn
				? s_churnTextureSet : s_skidTextureSet;
			bool mayEmit = textureSet && s_skidCredit >= 1.0f && emitted < 2;
			float intensity = SkidMarks::Intensity(patch.slipPower, patch.capacity,
				kSkidFullScrubSpeed);
			SkidMarks::Segment segment;
			if (!SkidMarks::Advance(skidTrack, contact.point, marking, markKind,
				mayEmit, 30.0f, 900.0f, intensity, dt, kSkidStampDwell, segment))
				continue;
			NiAVObject* target = GroundDecalTarget(contact.worldBody,
				contact.point.x, contact.point.y, contact.point.z);
			if (!target) {
				if (c.dynamicsTrace && s_skidDebugTargetMisses < 8) {
					Log("skid: w%u target missing at %.0f %.0f %.0f", contact.patch,
						contact.point.x, contact.point.y, contact.point.z);
					s_skidDebugTargetMisses++;
				}
				continue;
			}
			float tyreWidth = TreadWidth(veh, c, contact.patch >= 2);
			float width = tyreWidth / kSkidAtlasFill
				* (1.0f + kSkidBurnoutBloom * segment.intensity);
			if (width < kSkidWidthFloor) width = kSkidWidthFloor;
			else if (width > kSkidWidthCeiling) width = kSkidWidthCeiling;
			if (segment.stamp) {
				float half = width * kSkidStampHalfLength;
				segment.start.x = contact.point.x - sh * half;
				segment.start.y = contact.point.y - ch * half;
				segment.end.x = contact.point.x + sh * half;
				segment.end.y = contact.point.y + ch * half;
				segment.length = half * 2.0f;
			}
			float shade = markKind == SkidMarks::kChurn
				? SkidMarks::Shade(kSkidChurnShadeLight, kSkidChurnShadeDark, segment.intensity)
				: SkidMarks::Shade(kSkidRubberShadeLight, kSkidRubberShadeDark, segment.intensity);
			DecalManager* manager = DecalManager::GetSingleton();
			UInt32 queuedBefore = manager ? manager->list08.Count() : 0;
			NiVector3 localDirection;
			float rotation = SkidDecalRotation(target, segment, &localDirection);
			EmitSkidDecal(veh->parentCell, target, textureSet, segment,
				width, rotation, skidTrack.quadrant, shade);
			UInt32 queuedAfter = manager ? manager->list08.Count() : 0;
			s_skidCredit -= 1.0f;
			emitted++;
			if (c.dynamicsTrace && s_skidDebugEmits < 12) {
				NiRTTI* targetType = target->GetType();
				Log("skid: w%u uv %u kind/material %u/%d len %.1f width %.1f heat %.2f shade %.2f stamp %u dir %.0f/%.0f local %.0f/%.0f angle %.2f slip %.2f/%.2f surface %u target %p %s/%s decal %u no %u tri %u q %u>%u",
					contact.patch, skidTrack.quadrant, skidTrack.kind, contact.material,
					segment.length, width, segment.intensity, shade, segment.stamp ? 1 : 0,
					segment.end.x - segment.start.x, segment.end.y - segment.start.y,
					localDirection.x, localDirection.y, rotation,
					slipLong, slipLat,
					s_cur->wheelSurfaceRuntime.wheelSurface[contact.patch], target,
					targetType && targetType->name ? targetType->name : "?",
					target->GetName() ? target->GetName() : "?",
					HasDecalNode(target->m_parent) ? 1 : 0,
					ThisCall<bool>(0x4A19D0, target) ? 1 : 0,
					ThisCall<UInt32>(0x4A1FF0, target), queuedBefore, queuedAfter);
				s_skidDebugEmits++;
			}
		}
		for (int i = count; i < 6; i++) s_skidTracks[i] = SkidMarks::Track();
		if (count) s_skidNextTrack = (start + 1) % count;
	}

	static bool HasDecalNode(NiNode* parent)
	{
		if (!parent) return false;
		for (auto child = parent->m_children.Begin(); child; ++child) {
			if (*child && *(UInt32*)*child == kVtbl_BGSDecalNode) return true;
		}
		return false;
	}

	static bool EnsureDecalNode(NiNode* parent)
	{
		if (!parent) return false;
		if (HasDecalNode(parent)) return true;
		void* memory = Ni_Alloc<char>(kSize_BGSDecalNode);
		return memory && ThisCall<void*>(0x4EE120, memory, parent, false);
	}

	static NiAVObject* ResolveDecalGeometry(NiAVObject* geometry)
	{
		if (!geometry || !geometry->GetTriStrips()) return nullptr;
		return (HasDecalNode(geometry->m_parent) || EnsureDecalNode(geometry->m_parent))
			? geometry : nullptr;
	}

	static NiAVObject* PickDecalGeometry(NiAVObject* root, float x, float y, float z)
	{
		if (!root) return nullptr;
		if (root->GetTriStrips()) return ResolveDecalGeometry(root);
		NiPick pick(root);
		NiVector3 start = { x, y, z + 48.0f };
		NiVector3 direction = { 0, 0, -96.0f };
		if (!pick.Pick(start, direction)) return nullptr;

		float closestDelta = FLT_MAX;
		for (UInt16 i = 0; i < pick.results.Size(); i++) {
			NiPick::Result* hit = pick.results[i];
			if (!hit || !hit->result || !hit->result->GetTriStrips()) continue;
			float delta = fabsf(hit->intersect.z - z);
			if (delta < closestDelta) closestDelta = delta;
		}
		if (closestDelta > 16.0f) return nullptr;

		NiAVObject* selected = nullptr;
		float selectedRadius = -1.0f;
		float selectedDelta = FLT_MAX;
		for (UInt16 i = 0; i < pick.results.Size(); i++) {
			NiPick::Result* hit = pick.results[i];
			if (!hit || !hit->result || !hit->result->GetTriStrips()) continue;
			float delta = fabsf(hit->intersect.z - z);
			if (delta > closestDelta + 2.0f) continue;
			float radius = hit->result->m_kWorldBound
				? hit->result->m_kWorldBound->radius : 0;
			if (!selected || radius > selectedRadius) {
				selected = hit->result;
				selectedRadius = radius;
				selectedDelta = delta;
			}
		}
		if (selected && s_cfg.dynamicsTrace && s_skidDebugPicks < 12) {
			Log("skid pick: %s dz %.2f radius %.1f hits %u",
				selected->GetName() ? selected->GetName() : "?", selectedDelta,
				selectedRadius, pick.numResults);
			s_skidDebugPicks++;
		}
		return ResolveDecalGeometry(selected);
	}

	static NiAVObject* GroundDecalTarget(UInt8* worldBody, float x, float y, float z)
	{
		if (!worldBody) return nullptr;
		hkpWorldObject* object = (hkpWorldObject*)worldBody;
		NiAVObject* root = CdeclCall<NiAVObject*>(0xC7FA90, &object->cdBody);
		if (NiAVObject* target = PickDecalGeometry(root, x, y, z)) return target;
		TES* tes = TES::GetSingleton();
		if (!tes) return nullptr;
		NiPoint2 landPos(x, y);
		return PickDecalGeometry(ThisCall<NiAVObject*>(0x457620, tes, &landPos), x, y, z);
	}

	UInt8* FindTyreBone(UInt8* root, const char* wheelName)
	{
		char buf[16];
		snprintf(buf, sizeof buf, "Tyre%s", wheelName + 5);
		NiAVObject* o = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
			kAddr_GetObjectByName)(root, buf);
		return o && o->GetNiNode() ? (UInt8*)o : nullptr;
	}

	void WheelFootprint(const Config& c, float& front, float& rear, float& rear2,
		float& half)
	{
		front = EffectiveDynamicsFrontDistance(c);
		rear = EffectiveDynamicsRearDistance(c);
		rear2 = 0;
		if (c.tandemRear) {
			if (c.probeRearX < -10.0f) rear = -c.probeRearX;
			if (c.probeRear2X < -10.0f) rear2 = -c.probeRear2X;
		}
		half = c.bicycle ? 0 : EffectiveDynamicsHalfTrack(c);
	}

	bool TyreHitCheck(TESObjectREFR* veh, const NiVector3& pos, float damage)
	{
		UInt8* root = GetVehicleNode(veh);
		if (!root || !veh->baseForm) return false;
		UInt32 profileID = OneBody::ProfileFormForRef(veh);
		Config* p = ProfileForForm(profileID ? profileID : veh->baseForm->refID);
		const Config& c = p ? *p : s_cfgGlobal;
		//gunfire respects the same opt-out as crash pops
		if (!c.tyrePop) return false;
		VehicleSessionState* bank = SessionForVehicle(veh->refID);
		bool driven = bank && bank->driving;
		UInt8 mask = driven ? bank->tyrePopped : s_tyreStateMap[veh->refID];
		static const char* wn[6] = { "WheelFL", "WheelFR", "WheelRL", "WheelRR", "WheelR2L", "WheelR2R" };
		//the direct hull owns the real impact point; model space keeps rolled and sloped
		//cars honest and the impact side prevents a shot tunnelling to the far tyre
		float front, rear, rear2, half;
		WheelFootprint(c, front, rear, rear2, half);
		NiAVObject* vehicleRoot = (NiAVObject*)root;
		NiVector3 delta = { pos.x - vehicleRoot->m_transformWorld.translate.x,
			pos.y - vehicleRoot->m_transformWorld.translate.y,
			pos.z - vehicleRoot->m_transformWorld.translate.z };
		NiVector3 local;
		if (profileID) local = WorldDeltaToLocal(vehicleRoot, delta);
		else {
			float yaw = veh->rotation.z;
			float sh = sinf(yaw), ch = cosf(yaw);
			local = { delta.x * sh + delta.y * ch,
				-delta.x * ch + delta.y * sh, delta.z };
		}
		TyreHitSelection::Geometry geometry;
		geometry.forward = local.x;
		geometry.side = local.y;
		geometry.height = local.z;
		geometry.frontDistance = front;
		geometry.rearDistance = rear;
		geometry.rearDistance2 = rear2;
		geometry.halfTrack = half;
		geometry.frontRadius = c.wheelRadF;
		geometry.rearRadius = c.wheelRadR;
		geometry.poppedMask = mask;
		int bestWheel = TyreHitSelection::Select(geometry);
		float nearest = 1.0e9f;
		int nearestWheel = -1;
		int side = half > 10.0f && local.y < 0 ? 1 : 0;
		auto considerNearest = [&](int wheel, float centre, float rad) {
			if (mask & (1 << wheel)) return;
			float dx = local.x - centre, dz = local.z - rad;
			float d2 = dx * dx + dz * dz;
			if (d2 < nearest) { nearest = d2; nearestWheel = wheel; }
		};
		considerNearest(side, front, c.wheelRadF);
		considerNearest(2 + side, -rear, c.wheelRadR);
		if (rear2 > 0)
			considerNearest(4 + side, -rear2, c.wheelRadR);
		if (bestWheel >= 0) {
			int i = bestWheel;
			if (c.tyreLeakDamage > 0 && std::isfinite(damage) && damage < c.tyreLeakDamage) {
				if (driven) bank->tyreLeak |= 1 << i;
				else {
					s_tyreLeakMap[veh->refID] |= 1 << i;
					QueueDeflateJob(veh->refID, (UInt8)i, true);
					NoteSeenVehicle(veh->refID);
				}
				CornerMessage("A tyre is losing air.");
				Log("tyre: leak %08X wheel %s damage %.0f", veh->refID, wn[i], damage);
				return true;
			}
			mask |= 1 << i;
			if (driven) {
				//the hit hook runs under the shooter's bank, write the owner's mask
				bank->tyrePopped = mask;
				if (bank == &s_playerSession) CornerMessage("A tyre has blown out.");
			}
			else {
				s_tyreStateMap[veh->refID] = mask;
				QueueDeflateJob(veh->refID, (UInt8)i);
				NoteSeenVehicle(veh->refID);
			}
			PlayVehicleSound(c.sndTyrePop);
			SpawnSmokeEffect(veh);
			Log("tyre: shot pop %08X wheel %s mask %X hit %.0f/%.0f/%.0f", veh->refID, wn[i], mask,
				pos.x, pos.y, pos.z);
			return true;
		}
		if (nearestWheel >= 0) {
			Log("tyre: hit %08X missed wheels, nearest %s at %.0f (hit %.0f/%.0f/%.0f)",
				veh->refID, wn[nearestWheel], sqrtf(nearest), pos.x, pos.y, pos.z);
			if (s_tyreDbgDump < 12) {
				s_tyreDbgDump++;
				Log("tyre: veh %08X base %08X pos %.0f/%.0f/%.0f mask %X",
					veh->refID, veh->baseForm->refID, veh->position.x, veh->position.y,
					veh->position.z, mask);
				for (int i = 0; i < 6; i++) {
					UInt8* n = ((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(root, wn[i]);
					if (!n) continue;
					const float* wt = (const float*)(n + 0x8C);
					Log("tyre: %s world %.0f/%.0f/%.0f", wn[i], wt[0], wt[1], wt[2]);
				}
			}
		}
		return false;
	}

	bool TyreRayHitCheck(TESObjectREFR* veh, const NiVector3& origin,
		const NiVector3& direction, float maxDistance, float damage)
	{
		UInt8* root = GetVehicleNode(veh);
		if (!root || !veh->baseForm) return false;
		UInt32 profileID = OneBody::ProfileFormForRef(veh);
		Config* p = ProfileForForm(profileID ? profileID : veh->baseForm->refID);
		const Config& c = p ? *p : s_cfgGlobal;
		if (!c.tyrePop) return false;
		VehicleSessionState* bank = SessionForVehicle(veh->refID);
		UInt8 mask = bank && bank->driving ? bank->tyrePopped : s_tyreStateMap[veh->refID];
		float front, rear, rear2, half;
		WheelFootprint(c, front, rear, rear2, half);
		NiAVObject* vehicleRoot = (NiAVObject*)root;
		NiVector3 originDelta = { origin.x - vehicleRoot->m_transformWorld.translate.x,
			origin.y - vehicleRoot->m_transformWorld.translate.y,
			origin.z - vehicleRoot->m_transformWorld.translate.z };
		NiVector3 localOrigin = WorldDeltaToLocal(vehicleRoot, originDelta);
		NiVector3 localDirection = WorldDeltaToLocal(vehicleRoot, direction);
		TyreHitSelection::Geometry geometry;
		geometry.frontDistance = front;
		geometry.rearDistance = rear;
		geometry.rearDistance2 = rear2;
		geometry.halfTrack = half;
		geometry.frontRadius = c.wheelRadF;
		geometry.rearRadius = c.wheelRadR;
		geometry.poppedMask = mask;
		TyreHitSelection::Ray ray;
		ray.originForward = localOrigin.x;
		ray.originSide = localOrigin.y;
		ray.originHeight = localOrigin.z;
		ray.directionForward = localDirection.x;
		ray.directionSide = localDirection.y;
		ray.directionHeight = localDirection.z;
		int wheel = TyreHitSelection::SelectRay(geometry, ray);
		if (wheel < 0) return false;
		float localForward = wheel < 2 ? front : (wheel < 4 ? -rear : -rear2);
		float localSide = half <= 10.0f ? 0 : ((wheel & 1) ? -half : half);
		float localHeight = wheel < 2 ? c.wheelRadF : c.wheelRadR;
		const NiMatrix33& rotation = vehicleRoot->m_transformWorld.rotate;
		float scale = vehicleRoot->m_transformWorld.scale;
		NiVector3 hit = {
			vehicleRoot->m_transformWorld.translate.x + scale *
				(rotation.cr[0][0] * localForward + rotation.cr[0][1] * localSide
					+ rotation.cr[0][2] * localHeight),
			vehicleRoot->m_transformWorld.translate.y + scale *
				(rotation.cr[1][0] * localForward + rotation.cr[1][1] * localSide
					+ rotation.cr[1][2] * localHeight),
			vehicleRoot->m_transformWorld.translate.z + scale *
				(rotation.cr[2][0] * localForward + rotation.cr[2][1] * localSide
					+ rotation.cr[2][2] * localHeight)
		};
		if (maxDistance > 0) {
			//a flame ray ends where the engine probe stopped it, a wheel past that is behind cover
			float reach = maxDistance + localHeight + 4.0f;
			float ax = hit.x - origin.x, ay = hit.y - origin.y, az = hit.z - origin.z;
			if (ax * ax + ay * ay + az * az > reach * reach) {
				static UInt32 beyond = 0;
				if (++beyond <= 20)
					Log("tyre: ray wheel %d beyond range %.0f on %08X", wheel, maxDistance,
						veh->refID);
				return false;
			}
		}
		bool popped = TyreHitCheck(veh, hit, damage);
		if (popped)
			Log("tyre: ray selected wheel %d", wheel);
		return popped;
	}

	float BlowoutChance(const Config& c, float collisionSpeed, float landingDamage)
	{
		if (c.blowoutChance <= 0) return 0;
		//a crash counts from the speed that already damages the hull, a landing from a tenth of its health
		float crash = std::isfinite(collisionSpeed) ? (collisionSpeed - 10.0f) / 25.0f : 0;
		float serious = c.hullHealth > 0 ? c.hullHealth * 0.1f : 160.0f;
		float landing = std::isfinite(landingDamage) ? landingDamage / serious : 0;
		float severity = crash > landing ? crash : landing;
		if (severity <= 0) return 0;
		if (severity > 1) severity = 1;
		return c.blowoutChance * severity * severity;
	}

	void SaveTyres(NVSESerializationInterface* ser)
	{
		std::map<UInt32, UInt16> state;
		for (const auto& item : s_tyreStateMap) if (item.second) state[item.first] |= item.second;
		for (const auto& item : s_tyreLeakMap) if (item.second) state[item.first] |= item.second << 8;
		auto overlay = [&](const VehicleSessionState& bank) {
			if (!bank.driving || !bank.vehRefID || bank.cfg.livingMount) return;
			UInt16 bits = bank.tyrePopped | ((UInt16)bank.tyreLeak << 8);
			if (bits) state[bank.vehRefID] = bits;
			else state.erase(bank.vehRefID);
		};
		overlay(s_playerSession);
		for (UInt32 ai = 0; ai < kMaxAiSessions; ai++) overlay(s_aiSessions[ai]);
		if (!ser || !ser->OpenRecord('DRTY', 1)) return;
		ser->WriteRecord32((UInt32)state.size());
		for (const auto& item : state) {
			ser->WriteRecord32(item.first);
			ser->WriteRecord32(item.second);
		}
	}

	void LoadTyres(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if (!ser || version != 1 || length < 4) return;
		unsigned count = ser->ReadRecord32();
		if (length != 4 + count * 8 || count > 4096) {
			Log("tyre: rejected record version %u length %u count %u", version, length, count);
			return;
		}
		unsigned loaded = 0;
		for (unsigned i = 0; i < count; ++i) {
			UInt32 saved = ser->ReadRecord32(), bits = ser->ReadRecord32(), id = 0;
			if (!bits || !ser->ResolveRefID(saved, &id) || !id) continue;
			if (UInt32 migrated = OneBody::MigratedHullFor(id)) id = migrated;
			if (bits & 0xFF) s_tyreStateMap[id] = (UInt8)(bits & 0xFF);
			if (bits >> 8) s_tyreLeakMap[id] = (UInt8)(bits >> 8);
			++loaded;
		}
		Log("tyre: loaded %u/%u flats", loaded, count);
	}

	void ProcessDeflateJobs(float dt)
	{
		static const char* wn[6] = { "WheelFL", "WheelFR", "WheelRL", "WheelRR", "WheelR2L", "WheelR2R" };
		for (auto& j : s_deflateJobs) {
			if (!j.refID) continue;
			TESForm* form = LookupForm(j.refID);
			TESObjectREFR* veh = form && form->typeID == kFormType_TESObjectREFR
				? (TESObjectREFR*)form : nullptr;
			UInt8* root = veh && veh->parentCell && !AnySessionDriving(j.refID)
				? GetVehicleNode(veh) : nullptr;
			UInt8* n = root && j.wheel < 6 ? FindWheelNode(root, wn[j.wheel]) : nullptr;
			if (!n) {
				j = DeflateJob();
				continue;
			}
			NiNode* puncture = PuncturedTyre::Find((NiAVObject*)n);
			if (puncture) {
				auto& bits = j.leak ? s_tyreLeakMap : s_tyreStateMap;
				auto state = bits.find(j.refID);
				if (state == bits.end() || !(state->second & (1 << j.wheel))) {
					j = DeflateJob();
					continue;
				}
			}
			j.t += (j.leak ? TyreDeformation::kLeakRate : puncture ? TyreDeformation::kDeflateRate : TyreDeformation::kInflateRate) * dt;
			float p = j.t > 1.0f ? 1.0f : j.t;
			TyreVisualBase& base = s_tyreVisualBase[j.refID];
			if (!(base.valid & (1 << j.wheel))) {
				base.z[j.wheel] = ((float*)(n + 0x58))[2]
					+ PuncturedTyre::CurrentDrop((NiAVObject*)n);
				base.valid |= 1 << j.wheel;
			}
			UInt8* tyre = FindTyreBone(root, wn[j.wheel]);
			UInt32 profileID = OneBody::ProfileFormForRef(veh);
			Config* profile = veh->baseForm ? ProfileForForm(profileID ? profileID : veh->baseForm->refID) : nullptr;
			const Config& c = profile ? *profile : s_cfgGlobal;
			float radius = j.wheel < 2 ? c.wheelRadF : c.wheelRadR;
			float drop = puncture ? PuncturedTyre::Drop(puncture, p) : TyreDeformation::StanceDrop(radius, p);
			float shrink = radius > 1.0f ? 1.0f - drop / radius : 1.0f;
			if (puncture) *(float*)(n + 0x64) = 1.0f;
			else if (tyre) {
				*(float*)(n + 0x64) = 1.0f;
				((NiAVObject*)tyre)->m_transformLocal.scale = shrink;
			}
			else *(float*)(n + 0x64) = shrink;
			((float*)(n + 0x58))[2] = base.z[j.wheel] - drop;
			UpdateSceneObject(n);
			if (puncture) PuncturedTyre::ApplyParked(veh, puncture, p, j.wheel);
			if (j.t >= 1.0f) {
				if (j.leak) {
					s_tyreStateMap[j.refID] |= 1 << j.wheel;
					s_tyreLeakMap[j.refID] &= ~(1 << j.wheel);
				}
				if (puncture) Log("tyre: deform %08X %s flat 1 drop %.2f", j.refID, wn[j.wheel], drop);
				if (veh->IsActor()) ParkedConform((Actor*)veh);
				else if (!MotorcycleParking::Settle(veh)) OneBody::RequestParkedDatum(veh->refID);
				j = DeflateJob();
			}
		}
	}

	void ResetDynamicsTyreMemory()
	{
		DrivingDynamics::ResetTyreMemory(s_dynamics);
	}
}
