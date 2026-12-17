#include "VehicleProfiles.h"
#include "nvse/GameAPI.h"
#include "ScrapyardCrusher.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "HeadlightRuntime.h"
#include "HeadlightAccess.h"
#include "HeadlightPolicy.h"
#include "Config.h"
#include "OneBody.h"
#include "BodyDeformation.h"
#include "SceneApi.h"
#include "HavokBodyApi.h"
#include "SceneQueries.h"
#include "Log.h"
#include <map>
#include <cmath>

namespace Drivables
{
	static std::map<UInt32, UInt8> s_lampStateMap;	//dead headlamp mask, bit 1 left bit 2 right, session only

	UInt8 LampMaskFor(UInt32 refID)
	{
		auto found = s_lampStateMap.find(refID);
		return found != s_lampStateMap.end() ? found->second : 0;
	}

	bool HasMountedHeadlights(const HeadlightState& state)
	{
		return state.headlightPoints[0] || state.headlightPoints[1];
	}

	void ClearMountedHeadlights(HeadlightState& state)
	{
		state.mountedRefID = 0;
	}

	struct HeadlightMount
	{
		NiAVObject* headlightAnchors[2] = {};
		NiAVObject* headlightMountBody = nullptr;
		NiVector3 headlightMountLocal = {};
	};

	static TESObjectREFR* HeadlightVehicle(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		return form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
	}

	static HeadlightMount ResolveHeadlightMount(TESObjectREFR* veh, const Config& config)
	{
		HeadlightMount mount;
		NiAVObject* root = (NiAVObject*)GetVehicleNode(veh);
		if (!root) return mount;
		static NiFixedString names[] = { NiFixedString::Intern("HeadlightL"),
			NiFixedString::Intern("HeadlightR"), NiFixedString::Intern("Body") };
		for (UInt32 i = 0; i < 2; i++) {
			NiAVObject* anchor = root->GetObjectByName(&names[i]);
			if (anchor && anchor->GetNiNode()) mount.headlightAnchors[i] = anchor;
		}
		if (!mount.headlightAnchors[0] && !mount.headlightAnchors[1]) {
			mount.headlightMountBody = root->GetObjectByName(&names[2]);
			mount.headlightMountLocal = NiVector3(
				HeadlightPolicy::MountForward(config.dynamicsFrontDistance), 0,
				HeadlightPolicy::MountHeight(config.dynamicsCGHeight));
		}
		return mount;
	}

	void SetHeadlightSideVisible(UInt32 refID, UInt32 side, bool visible)
	{
		if (side >= 2) return;
		static NiFixedString names[2][2] = {
			{ NiFixedString::Intern("HeadlightConeL"), NiFixedString::Intern("HeadlampGlowL") },
			{ NiFixedString::Intern("HeadlightConeR"), NiFixedString::Intern("HeadlampGlowR") }
		};
		for (UInt32 i = 0; i < 2; i++) {
			NiAVObject* root = (NiAVObject*)GetVehicleNode(HeadlightVehicle(refID));
			if (!root) return;
			TempNiRefObject holdRoot(root);
			NiAVObject* object = root->GetObjectByName(&names[side][i]);
			if (!object || ((object->m_flags & NiAVObject::kNiFlag_Hidden) != 0) == !visible) continue;
			TempNiRefObject holdObject(object);
			object->SetHidden(!visible);
			UpdateSceneObject((UInt8*)object);
		}
	}

	static bool HasHeadlightMount(const HeadlightMount& state)
	{
		return state.headlightAnchors[0] || state.headlightAnchors[1] || state.headlightMountBody;
	}

	static NiVector3 HeadlightWorldPosition(const HeadlightMount& state, UInt32 refID)
	{
		if (state.headlightAnchors[0] && state.headlightAnchors[1]) {
			//a shot-out lamp shifts the sources onto the survivor
			UInt8 dead = LampMaskFor(refID) & 3;
			if (dead == 1) return state.headlightAnchors[1]->WorldTranslate();
			if (dead == 2) return state.headlightAnchors[0]->WorldTranslate();
			NiVector3 left = state.headlightAnchors[0]->WorldTranslate();
			NiVector3 right = state.headlightAnchors[1]->WorldTranslate();
			return NiVector3((left.x + right.x) * 0.5f, (left.y + right.y) * 0.5f,
				(left.z + right.z) * 0.5f);
		}
		if (state.headlightAnchors[0]) return state.headlightAnchors[0]->WorldTranslate();
		if (state.headlightAnchors[1]) return state.headlightAnchors[1]->WorldTranslate();
		if (!state.headlightMountBody) return NiVector3(0, 0, 0);
		const NiMatrix33& rot = state.headlightMountBody->WorldRotate();
		const NiVector3& pos = state.headlightMountBody->WorldTranslate();
		float scale = state.headlightMountBody->m_transformWorld.scale;
		const NiVector3& local = state.headlightMountLocal;
		return NiVector3(
			pos.x + scale * (rot.cr[0][0] * local.x + rot.cr[0][1] * local.y
				+ rot.cr[0][2] * local.z),
			pos.y + scale * (rot.cr[1][0] * local.x + rot.cr[1][1] * local.y
				+ rot.cr[1][2] * local.z),
			pos.z + scale * (rot.cr[2][0] * local.x + rot.cr[2][1] * local.y
				+ rot.cr[2][2] * local.z));
	}

	NiPointLight* CreateStandaloneHeadlight(TESObjectLIGH* form,
		float radius, float fadeScale)
	{
		NiPointLight* point = NiPointLight::Create();
		if (!point) return nullptr;
		InterlockedIncrement(&point->m_uiRefCount);
		point->m_flags &= ~NiAVObject::kNiFlag_Culled;
		point->m_flags |= NiAVObject::kNiFlag_DisplayObject
			| NiAVObject::kNiFlag_IsPointLight | NiAVObject::kNiFlag_DoneInitLights;
		point->switchState = true;
		point->effectType = NiDynamicEffect::kEffect_PointLight;
		point->resetTraits = false;
		point->extraFlags = 0;
		point->ambientColor = NiColor(0, 0, 0);
		point->diffuseColor = NiColor(form->red / 255.0f, form->green / 255.0f,
			form->blue / 255.0f);
		point->fadeValue = form->fadeValue * fadeScale;
		point->radius = radius;
		point->radius0E4 = 1.0f;
		point->baseLight = form;
		point->obj0EC = nullptr;
		point->m_transformLocal.scale = 1.0f;
		point->m_transformWorld.scale = 1.0f;
		return point;
	}

	static bool QueueStandaloneHeadlight(NiPointLight* point)
	{
		ShadowSceneNode* scene = ShadowSceneNode::GetSingleton();
		if (!scene || !point) return false;
		if (scene->FindPointLight(point)) return true;
		return scene->QueuePointLight(point, true) != nullptr;
	}

	void PlaceStandaloneLight(NiPointLight* point, const NiVector3* world)
	{
		if (!point) return;
		bool on = world != nullptr;
		if (on) {
			point->LocalTranslate() = *world;
			point->WorldTranslate() = *world;
			if (!QueueStandaloneHeadlight(point)) return;
		}
		if (point->switchState != on) {
			point->switchState = on;
			point->SetHidden(!on);
			UpdateSceneObject((UInt8*)point);
		}
		if (!on) return;
		if (ShadowSceneNode* scene = ShadowSceneNode::GetSingleton())
			if (LightingData* data = scene->FindPointLight(point)) scene->UpdateQueuedLight(data);
	}

	static NiVector3 HeadlightForward(const HeadlightMount& state, float yaw)
	{
		NiAVObject* basis = state.headlightAnchors[0] ? state.headlightAnchors[0]
			: state.headlightAnchors[1] ? state.headlightAnchors[1] : state.headlightMountBody;
		if (basis) {
			const NiMatrix33& rot = basis->WorldRotate();
			return NiVector3(rot.cr[0][0], rot.cr[1][0], rot.cr[2][0]);
		}
		return NiVector3(sinf(yaw), cosf(yaw), 0);
	}

	void RefreshHeadlightRenderData(HeadlightState& state, const Config& config, UInt32 refID, float yaw, float steer, const SceneQueries::Context& query, TESObjectREFR* veh)
	{
		if (!state.lightsOn || !state.casting || !HasMountedHeadlights(state)) return;
		HeadlightMount mount = ResolveHeadlightMount(veh, config);
		bool pressed = ScrapyardCrusher::Pressing(veh);
		bool visible = !pressed && HasHeadlightMount(mount);
		if (pressed) {
			SetHeadlightSideVisible(refID, 0, false);
			SetHeadlightSideVisible(refID, 1, false);
		}
		for (NiPointLight* point : state.headlightPoints)
			if (point) {
				point->switchState = visible;
				point->SetHidden(!visible);
			}
		if (!visible) return;
		ShadowSceneNode* scene = ShadowSceneNode::GetSingleton();
		if (!scene) return;
		NiVector3 world = HeadlightWorldPosition(mount, refID);
		NiVector3 forward = HeadlightForward(mount, yaw);
		if (state.headlightPoints[0]) {
			state.headlightPoints[0]->LocalTranslate() = world;
			state.headlightPoints[0]->WorldTranslate() = world;
		}
		if (state.headlightPoints[1] && veh) {
			float swing = Headlamps(config) == 1 ? 0 : HeadlightPolicy::BeamSwing(steer);
			float sw = sinf(swing), cw = cosf(swing);
			NiVector3 dir(forward.x * cw - forward.y * sw,
				forward.x * sw + forward.y * cw,
				forward.z - HeadlightPolicy::kBeamTilt);
			float len = sqrtf(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
			if (len > 0.001f) { dir.x /= len; dir.y /= len; dir.z /= len; }
			float range = HeadlightPolicy::kBeamRange;
			float frac = -1.0f;
			SceneQueries::ProbeRay(query, { world,
				{ world.x + dir.x * range, world.y + dir.y * range,
				world.z + dir.z * range }, VehicleFilterInfo(veh, 37) }, { &frac });
			float distance = HeadlightPolicy::BeamDistance(frac);
			NiVector3 pool(world.x + dir.x * distance,
				world.y + dir.y * distance,
				world.z + dir.z * distance + HeadlightPolicy::kBeamLift);
			state.headlightPoints[1]->LocalTranslate() = pool;
			state.headlightPoints[1]->WorldTranslate() = pool;
		}
		for (NiPointLight* point : state.headlightPoints)
			if (point)
				if (LightingData* data = scene->FindPointLight(point))
					scene->UpdateQueuedLight(data);
		UInt8 dead = LampMaskFor(refID);
		for (UInt32 i = 0; i < 2; i++)
			SetHeadlightSideVisible(refID, i, (dead & (1 << i)) == 0);
	}

	bool SetHeadlights(HeadlightState& state, const Config& config, UInt32 refID, TESObjectREFR* veh, bool on, bool cast)
	{
		if (on) {
			if (!veh || !HasHeadlights(config)) return false;
			if (HeadlightPolicy::AllBroken(LampMaskFor(refID), Headlamps(config) == 1)) return false;
			HeadlightMount mount = ResolveHeadlightMount(veh, config);
			if (!HasHeadlightMount(mount)) return false;
			if (cast && state.mountedRefID != refID) {
				UInt32 lightID = SharedVehicleForm(0x000ADD);
				TESForm* form = LookupForm(lightID);
				if (!form || form->typeID != kFormType_TESObjectLIGH) return false;
				{
					UInt8* root = GetVehicleNode(veh);
					if (!root) return false;
					TempNiRefObject holdRoot((NiAVObject*)root);
					ThisCall<void>(0xA5A040, root);
					UpdateSceneObject(root);
				}
				mount = ResolveHeadlightMount(HeadlightVehicle(refID), config);
				form = LookupForm(lightID);
				if (!HasHeadlightMount(mount) || !form || form->typeID != kFormType_TESObjectLIGH) return false;
				if (!state.headlightPoints[0])
					state.headlightPoints[0] = CreateStandaloneHeadlight((TESObjectLIGH*)form,
						HeadlightPolicy::kSourceRadius, 1.0f);
				if (!state.headlightPoints[1])
					state.headlightPoints[1] = CreateStandaloneHeadlight((TESObjectLIGH*)form,
						HeadlightPolicy::kBeamRadius, HeadlightPolicy::kBeamFadeScale);
				NiVector3 world = HeadlightWorldPosition(mount, refID);
				for (NiPointLight* point : state.headlightPoints)
					if (point) {
						point->LocalTranslate() = world;
						point->WorldTranslate() = world;
					}
				if (!QueueStandaloneHeadlight(state.headlightPoints[0])) return false;
				QueueStandaloneHeadlight(state.headlightPoints[1]);
				state.mountedRefID = refID;
				UInt32 mounted = (state.headlightPoints[0] ? 1 : 0) + (state.headlightPoints[1] ? 1 : 0);
				Log("headlights: mounted %u on %08X dead %X", mounted, refID, LampMaskFor(refID));
			}
		}
		bool show = on && !ScrapyardCrusher::Pressing(veh);
		bool lit = show && cast;
		for (NiPointLight* point : state.headlightPoints)
			if (point) {
				point->switchState = lit;
				point->SetHidden(!lit);
				UpdateSceneObject((UInt8*)point);
			}
		UInt8 dead = LampMaskFor(refID);
		for (UInt32 i = 0; i < 2; i++)
			SetHeadlightSideVisible(refID, i, show && (dead & (1 << i)) == 0);
		if (state.lightsOn != on) Log("headlights: %s %08X", on ? "on" : "off", refID);
		state.lightsOn = on;
		state.casting = on && cast;
		return true;
	}

	bool AutomaticHeadlightsWanted(TESObjectREFR* veh)
	{
		bool interior = veh && veh->parentCell && veh->parentCell->IsInterior();
		GameTimeGlobals* time = GameTimeGlobals::Get();
		float hour = time && time->hour ? time->hour->data : 12.0f;
		float sunriseEnd = 6.5f;
		float sunsetBegin = 18.0f;
		if (!interior)
			if (Sky* sky = Sky::Get()) {
				sunriseEnd = sky->GetSunriseEnd();
				sunsetBegin = sky->GetSunsetBegin();
				//the sky's own hour is the one the player is shown, a race can hold it apart from the clock
				hour = sky->gameHour;
			}
		return HeadlightPolicy::IsDark(interior, hour, sunriseEnd, sunsetBegin);
	}

	void ApplyLampState(TESObjectREFR* veh, UInt8 mask)
	{
		if (ScrapyardCrusher::Pressing(veh)) mask = 3;
		UInt8* root = GetVehicleNode(veh);
		if (!root) return;
		UInt8 dented=BodyDeformation::HiddenHeadlamps(veh);
		static const char* faces[2] = { "HeadlampDeadL", "HeadlampDeadR" };
		for (UInt32 i = 0; i < 2; i++) {
			NiAVObject* shape = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
				kAddr_GetObjectByName)(root, faces[i]);
			if (!shape) continue;
			bool dead = (mask & (1 << i)) != 0 && !(dented & (1 << i));
			if (((shape->m_flags & 1) != 0) == !dead) continue;
			shape->SetHidden(!dead);
			UpdateSceneObject((UInt8*)shape);
		}
	}

	void RefreshBodyHeadlamps(UInt32 refID)
	{
		auto form=LookupForm(refID);
		auto ref=form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		if (ref && !ref->IsDeleted() && !ref->GetDisabled()) ApplyLampState(ref,LampMaskFor(refID));
	}

	static void KillLamp(TESObjectREFR* veh, UInt32 side, const char* why, bool announce)
	{
		UInt8 dead = LampMaskFor(veh->refID) | (UInt8)(1 << side);
		s_lampStateMap[veh->refID] = dead;
		NoteSeenVehicle(veh->refID);
		ApplyLampState(veh, dead);
		if (announce) CornerMessage("Headlamp shattered.");
		UInt32 profileID = OneBody::ProfileFormForRef(veh);
		Config* p = veh->baseForm
			? ProfileForForm(profileID ? profileID : veh->baseForm->refID) : nullptr;
		PlayVehicleSound(p ? p->sndHeadlamp : DefaultHeadlampSound(), 1.0f);
		DamageMountedLamp(veh, side, dead, announce);
		Log("lamp: %s killed %s on %08X mask %X", why, side ? "R" : "L",
			veh->refID, dead);
	}

	void BreakBodyHeadlamps(UInt32 refID, UInt8 mask)
	{
		for (unsigned side=0;side<2;++side) {
			if (!(mask & (1u << side)) || (LampMaskFor(refID) & (1u << side))) continue;
			auto form = LookupForm(refID);
			auto ref = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
			if (!ref || ref->IsDeleted() || ref->GetDisabled()) return;
			KillLamp(ref,side,"body dent",false);
		}
	}

	bool LampHitCheck(TESObjectREFR* veh, const NiVector3& pos, bool announce)
	{
		if (!veh || !veh->baseForm) return false;
		UInt8* root = GetVehicleNode(veh);
		if (!root) return false;
		UInt8 dead = LampMaskFor(veh->refID);
		if ((dead & 3) == 3) return false;
		static const char* names[2] = { "HeadlightL", "HeadlightR" };
		for (UInt32 i = 0; i < 2; i++) {
			if (dead & (1 << i)) continue;
			NiAVObject* anchor = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
				kAddr_GetObjectByName)(root, names[i]);
			if (!anchor) continue;
			const NiVector3& world = anchor->WorldTranslate();
			float dx = pos.x - world.x, dy = pos.y - world.y, dz = pos.z - world.z;
			if (dx * dx + dy * dy + dz * dz > 24.0f * 24.0f) continue;
			KillLamp(veh, i, "shot", announce);
			return true;
		}
		return false;
	}

	void CrashLamps(TESObjectREFR* veh, float appliedDamage, bool single, bool announce)
	{
		//deformable bodies use the contact region to choose the damaged lamp
		if (BodyDeformation::Supports(OneBody::ProfileFormForRef(veh))) return;
		//only a violent crash pops a lamp, ordinary knocks would strip the fleet
		if (appliedDamage <= 90.0f) return;
		UInt8 dead = LampMaskFor(veh->refID);
		if (HeadlightPolicy::AllBroken(dead, single)) return;
		static UInt32 rng = 0x51D3A97;
		rng = rng * 1664525 + 1013904223;
		UInt32 side = single ? 0 : (rng >> 8) & 1;
		if (dead & (1 << side)) side ^= 1;
		KillLamp(veh, side, "crash", announce);
	}

	void ForgetLampDamage(UInt32 refID) { s_lampStateMap.erase(refID); }
	void ClearLampDamage() { s_lampStateMap.clear(); }
	void TransferLampDamage(UInt32 source, UInt32 destination)
	{
		auto found = s_lampStateMap.find(source);
		if (found == s_lampStateMap.end()) return;
		s_lampStateMap[destination] = found->second;
		s_lampStateMap.erase(found);
	}
}
