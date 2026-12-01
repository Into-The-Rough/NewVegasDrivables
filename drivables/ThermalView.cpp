#include "VehicleProfiles.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameSettings.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "drivables/MissileCamera.h"
#include "drivables/VehicleCombat.h"
#include "nvse/nvse/SafeWrite.h"
#include "internal/settings_enum.h"
#include "internal/havok.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/EngineUI.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cctype>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <algorithm>
#include "drivables/CoreState.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include "drivables/VehicleCombat.h"
#include "drivables/PostFx.h"
#include "drivables/ThermalView.h"
#include "drivables/RideControls.h"
#include "drivables/ShipWeapons.h"

using namespace Drivables;

namespace ThermalView
{
	//VATSHighlightData hangs off InterfaceManager+0x1DC, 0x705910 fetches it and
	//returns null before the hud exists. +0x00 mode, +0x04 target ref and +0x08 its
	//node, +0x0C count, +0x10 flashing index, +0x14 pairs of ref and NiPointer
	//node, 32 max. mode 1 draws the list at 0x801880 with the selection shader,
	//mode 0 draws the target at 0x801450 through a force-show, so the hull parks
	//as the target while the view is on and nothing is left behind after. the
	//list render itself is what fills the heat mask the post pass samples
	constexpr UInt32 kFunc_HighlightData = 0x705910;
	constexpr UInt32 kFunc_HighlightAdd = 0x800D50;		//adopts the ref as target when none
	constexpr UInt32 kFunc_HighlightClear = 0x800ED0;	//releases the list, target untouched
	constexpr UInt32 kFunc_NiPointerAssign = 0x66B0D0;	//NiPointer::CloneObject, ref counted
	constexpr UInt32 kFunc_ApplyImod = 0x5299A0;
	constexpr UInt32 kFunc_RemoveImodInstance = 0x5293F0;	//walks the live list, a stale pointer is a no-op
	constexpr UInt32 kFunc_IsHostileTo = 0x8B06D0;
	constexpr UInt32 kThermalImodLow = 0x000B5F;	//DrvThermalIS, the fallback palette without the post pass
	constexpr UInt32 kMaxHighlighted = 31;			//32 trips the console's target count warning
	constexpr float kLockRange = 14000.0f;
	constexpr float kLockCosCone = 0.9962f;	//5 degrees
	constexpr float kLockAcquire = 0.45f;
	constexpr float kLockHold = 0.5f;
	//a hunting ride is a big fast target: a wider cone, a quicker acquire, a longer hold
	constexpr float kRideLockCosCone = 0.9781f;	//12 degrees
	constexpr float kRideLockAcquire = 0.3f;
	constexpr float kRideLockHold = 1.5f;
	constexpr float kHeatRange = 9000.0f;
	constexpr float kCorpseCooling = 60.0f;
	constexpr UInt32 kCoolingSlots = 32;
	constexpr UInt32 kAddr_SceneGraph = 0x11DEB7C;	//camera at +0xAC
	constexpr float kHudHeight = 960.0f;		//virtual ui height, width follows the aspect
	constexpr float kLockNameAbove = 52.0f;
	constexpr UInt32 kLockNameChars = 24;

	enum { kOff, kWhiteHot, kBlackHot };
	enum Relation { kNeutral, kHostile, kFriendly };

	struct HudColour { float red, green, blue; };
	constexpr HudColour kHostileColour = { 255.0f, 70.0f, 60.0f };
	constexpr HudColour kPlainColour = { 255.0f, 255.0f, 255.0f };

	struct Cooling { UInt32 refID; float left; };

	static int s_mode = kOff;
	static void* s_imodInstance = nullptr;
	static UInt32 s_lockID = 0;
	static UInt32 s_designatedID = 0;
	static UInt32 s_candidateID = 0;
	static float s_candidateTime = 0;
	static float s_lockLost = 0;
	static float s_flash = 0;
	static float s_pulse = 0;
	static float s_diag = 0;
	static Cooling s_cooling[kCoolingSlots];
	static UInt32 s_coolingCount = 0;
	static bool s_hudLockShown = false;
	static int s_hudRangeShown = -1;
	static UInt32 s_hudNameID = 0;
	static int s_hudRelation = -1;
	static bool s_hudMsgShown = false;
	static UInt32 s_killID = 0;
	static float s_killTimer = 0;
	constexpr float kKillShow = 1.8f;
	static Actor* LiveActor(UInt32 refID);
	static void Muzzle(TESObjectREFR* veh, float* out);
	static void HideLeadPip();

	enum Cue { kNoCue, kAcquireCue, kLockCue, kKillCue };
	static Sound s_humSound, s_switchSound, s_targetSound;
	static bool s_audioAllowed = false;
	static bool s_acquireCued = false;
	static Cue s_targetCue = kNoCue;
	static float s_humCheck = 0;
	static float s_cueCooldown = 0;
	static const char* const kThermalSounds[] = {
		"Data\\Sound\\fx\\drivables\\vertibird\\thermal\\acquire.wav",
		"Data\\Sound\\fx\\drivables\\vertibird\\thermal\\lock.wav",
		"Data\\Sound\\fx\\drivables\\vertibird\\thermal\\kill.wav"
	};

	static void StopSound(Sound& sound)
	{
		if (sound.soundKey == 0xFFFFFFFF) return;
		ThisCall<bool>(0xAD88F0, &sound);
		sound = Sound();
	}

	static void StopTargetCue()
	{
		StopSound(s_targetSound);
		s_targetCue = kNoCue;
	}

	static void SilenceAudio()
	{
		StopSound(s_humSound);
		StopSound(s_switchSound);
		StopTargetCue();
		s_humCheck = 0;
	}

	//vehicle loop helpers follow the active ai bank; these handles belong to the
	//player's display and never bind to an actor, node or vehicle audio gain
	static bool StartSound(Sound& sound, const char* path, bool loop = false)
	{
		StopSound(sound);
		if (!s_audioAllowed) return false;
		UInt32 flags = BSGameSound::kFlag_2D | BSGameSound::kFlag_UnkBit8;
		if (loop) flags |= BSGameSound::kFlag_Loop;
		BSAudioManager::Get()->InitSoundPath(sound, path, flags);
		if (sound.soundKey == 0xFFFFFFFF) {
			Log("thermal audio: unavailable %s", path);
			return false;
		}
		//the donor files already carry the quiet mix; leave the native effects slider in charge
		sound.Play();
		return true;
	}

	static void PlayTargetCue(Cue cue)
	{
		if (!s_audioAllowed) return;
		StopTargetCue();
		if (StartSound(s_targetSound, kThermalSounds[cue - kAcquireCue]))
			s_targetCue = cue;
		s_cueCooldown = 0.7f;
	}

	static void PlaySwitch(bool off)
	{
		StopTargetCue();
		StartSound(s_switchSound, off
			? "Data\\Sound\\fx\\drivables\\vertibird\\thermal\\camera_out.wav"
			: "Data\\Sound\\fx\\drivables\\vertibird\\thermal\\camera_in.wav");
	}

	void UpdateAudio(bool allowed, float realDt)
	{
		s_audioAllowed = allowed;
		if (!allowed) {
			SilenceAudio();
			return;
		}
		if (std::isfinite(realDt) && realDt > 0) {
			float step = (std::min)(realDt, 0.2f);
			s_cueCooldown = (std::max)(0.0f, s_cueCooldown - step);
			s_humCheck -= step;
		}
		if (s_mode == kOff) {
			StopSound(s_humSound);
			return;
		}
		if (s_humCheck > 0) return;
		//native playback is asynchronous; give a new voice time before querying it
		s_humCheck = 3.0f;
		if (s_humSound.soundKey != 0xFFFFFFFF
			&& ThisCall<bool>(0xAD8930, &s_humSound)) return;
		bool started = StartSound(s_humSound,
			"Data\\Sound\\fx\\drivables\\vertibird\\thermal\\hum_lp.wav", true);
		Log("thermal audio: hum %s", started ? "requested" : "retry in 3s");
	}

	static void UpdateAcquisitionCue(bool missileCamera)
	{
		bool acquiring = !missileCamera && s_candidateID && s_candidateID != s_lockID;
		if (!acquiring) {
			if (s_targetCue == kAcquireCue) StopTargetCue();
			return;
		}
		if (!s_acquireCued && s_candidateTime >= 0.08f && s_cueCooldown <= 0
			&& s_audioAllowed) {
			s_acquireCued = true;
			PlayTargetCue(kAcquireCue);
		}
	}

	//NiCamera +0x9C is the world to camera 4x4, rows x y z w over (x y z 1), +0x100
	//the viewport left right top bottom in 0..1 with y up. mirrors the netimmerse
	//projection the project does not link. out is 0..1 from the top left
	bool WorldToScreen(const NiVector3& p, float* outX, float* outY)
	{
		UInt8* scene = *(UInt8**)kAddr_SceneGraph;
		UInt8* cam = scene ? *(UInt8**)(scene + 0xAC) : nullptr;
		if (!cam) return false;
		const float* m = (const float*)(cam + 0x9C);
		float w = m[12] * p.x + m[13] * p.y + m[14] * p.z + m[15];
		if (w < 0.001f) return false;
		float x = (m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3]) / w;
		float y = (m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7]) / w;
		const float* vp = (const float*)(cam + 0x100);
		float sx = (x + 1.0f) * 0.5f * (vp[1] - vp[0]) + vp[0];
		float sy = (y + 1.0f) * 0.5f * (vp[2] - vp[3]) + vp[3];
		*outX = sx;
		*outY = 1.0f - sy;
		return true;
	}

	bool WorldToView(const NiVector3& p, float* outX, float* outY, bool* ahead)
	{
		UInt8* scene = *(UInt8**)kAddr_SceneGraph;
		UInt8* cam = scene ? *(UInt8**)(scene + 0xAC) : nullptr;
		if (!cam) return false;
		const float* m = (const float*)(cam + 0x9C);
		float w = m[12] * p.x + m[13] * p.y + m[14] * p.z + m[15];
		float depth = (std::max)(std::fabs(w), 0.001f);
		float x = (m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3]) / depth;
		float y = (m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7]) / depth;
		if (!std::isfinite(x) || !std::isfinite(y)) return false;
		const float* vp = (const float*)(cam + 0x100);
		*outX = (x + 1.0f) * 0.5f * (vp[1] - vp[0]) + vp[0];
		*outY = 1.0f - ((y + 1.0f) * 0.5f * (vp[2] - vp[3]) + vp[3]);
		*ahead = w >= 0.001f;
		return true;
	}

	static void HideLockHud()
	{
		UInt8* root = HudRootTile();
		if (s_hudLockShown) {
			s_hudLockShown = false;
			s_hudRangeShown = -1;
			if (root) {
				TileFloat(HudTileChild(root, "vehLockBox"), "visible", 0);
				TileFloat(HudTileChild(root, "vehLockRng"), "visible", 0);
				TileFloat(HudTileChild(root, "vehLockName"), "visible", 0);
			}
		}
		HideLeadPip();
		if (s_hudMsgShown) {
			s_hudMsgShown = false;
			if (root) TileFloat(HudTileChild(root, "vehLockMsg"), "visible", 0);
		}
	}

	static bool ChestOnScreen(Actor* actor, float* bx, float* by)
	{
		NiVector3 chest = actor->position;
		if (!ShipWeapons::TargetPoint(actor->refID, chest)) chest.z += 80.0f;
		float sx, sy;
		unsigned w = 0, h = 0;
		if (!WorldToScreen(chest, &sx, &sy) || sx < 0 || sx > 1.0f || sy < 0 || sy > 1.0f
			|| !PostFx::ScreenSize(&w, &h) || !h) return false;
		*bx = sx * kHudHeight * (float)w / (float)h;
		*by = sy * kHudHeight;
		return true;
	}

	//the kill call: the bracket collapses on the body and the pane says so
	static void UpdateKillHud(float dt)
	{
		s_killTimer -= dt;
		UInt8* root = HudRootTile();
		TESForm* f = LookupForm(s_killID);
		Actor* corpse = f && f->IsActor() && ((Actor*)f)->parentCell ? (Actor*)f : nullptr;
		float bx, by;
		if (s_killTimer <= 0 || !root || !corpse || !ChestOnScreen(corpse, &bx, &by)) {
			s_killTimer = 0;
			HideLockHud();
			return;
		}
		UInt8* box = HudTileChild(root, "vehLockBox");
		UInt8* msg = HudTileChild(root, "vehLockMsg");
		float fade = 1.0f - (kKillShow - s_killTimer) / 0.4f;
		if (fade > 0) {
			s_hudLockShown = true;
			TileFloat(box, "visible", 1.0f);
			TileFloat(box, "x", bx - 32.0f);
			TileFloat(box, "y", by - 32.0f);
			TileFloat(box, "alpha", 230.0f * fade);
		}
		else if (s_hudLockShown) {
			s_hudLockShown = false;
			TileFloat(box, "visible", 0);
		}
		if (!s_hudMsgShown) {
			s_hudMsgShown = true;
			s_hudRangeShown = -1;
			TileFloat(HudTileChild(root, "vehLockRng"), "visible", 0);
			TileFloat(HudTileChild(root, "vehLockName"), "visible", 0);
			TileFloat(msg, "visible", 1.0f);
		}
		TileFloat(msg, "x", bx);
		TileFloat(msg, "y", by - 56.0f);
	}

	//the pipper sits where a nose gun round would meet the target, the target's own
	//motion carried forward by the round's flight time from the muzzle
	static NiVector3 s_leadLast, s_leadVel;
	static UInt32 s_leadTarget;
	static bool s_pipShown;

	static void HideLeadPip()
	{
		if (!s_pipShown) return;
		s_pipShown = false;
		if (UInt8* root = HudRootTile()) TileFloat(HudTileChild(root, "vehLockPip"), "visible", 0);
	}

	static void UpdateLeadPip(TESObjectREFR* veh, Actor* target, UInt8* pip, float dt)
	{
		NiVector3 aim;
		if (!pip || !ShipWeapons::TargetPoint(target->refID, aim) || !std::isfinite(dt) || dt <= 0) { HideLeadPip(); return; }
		if (s_leadTarget != target->refID) {
			s_leadTarget = target->refID;
			s_leadVel = {};
		}
		else {
			float k = 1.0f - expf(-dt / 0.25f);
			s_leadVel.x += ((aim.x - s_leadLast.x) / dt - s_leadVel.x) * k;
			s_leadVel.y += ((aim.y - s_leadLast.y) / dt - s_leadVel.y) * k;
			s_leadVel.z += ((aim.z - s_leadLast.z) / dt - s_leadVel.z) * k;
		}
		s_leadLast = aim;
		float m[3];
		Muzzle(veh, m);
		float dx = aim.x - m[0], dy = aim.y - m[1], dz = aim.z - m[2];
		float range = sqrtf(dx * dx + dy * dy + dz * dz);
		//a beam arrives the frame it fires, nothing to lead, the bracket is the aim point
		float speed = Drivables::GunLeadSpeed();
		if (!(speed > 1)) { HideLeadPip(); return; }
		float tof = range / speed;
		NiVector3 lead = { aim.x + s_leadVel.x * tof, aim.y + s_leadVel.y * tof, aim.z + s_leadVel.z * tof };
		float sx, sy;
		unsigned w = 0, h = 0;
		if (!WorldToScreen(lead, &sx, &sy) || sx < 0 || sx > 1 || sy < 0 || sy > 1
			|| !PostFx::ScreenSize(&w, &h) || !h) { HideLeadPip(); return; }
		if (!s_pipShown) { s_pipShown = true; TileFloat(pip, "visible", 1.0f); }
		TileFloat(pip, "x", sx * kHudHeight * (float)w / (float)h - 16.0f);
		TileFloat(pip, "y", sy * kHudHeight - 16.0f);
	}

	static bool HostileToPlayer(Actor* actor, PlayerCharacter* pc)
	{
		SInt32 reaction = 0;
		return ((bool(__thiscall*)(Actor*, Actor*, UInt8, SInt32*, UInt8))kFunc_IsHostileTo)(
			actor, pc, 0, &reaction, 0) || Drivables::HostileRideDriver(actor->refID);
	}

	static Relation RelationToPlayer(Actor* actor)
	{
		if (actor->isTeammate) return kFriendly;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		return pc && HostileToPlayer(actor, pc) ? kHostile : kNeutral;
	}

	static const HudColour& RelationColour(Relation relation)
	{
		return relation == kHostile ? kHostileColour : kPlainColour;
	}

	static void UpdateLockName(Actor* target, Relation relation, UInt8* box, UInt8* name, UInt8* rng)
	{
		if (relation != s_hudRelation) {
			const HudColour& colour = RelationColour(relation);
			UInt8* tinted[] = { box, name, rng };
			for (UInt8* tile : tinted) {
				TileFloat(tile, "red", colour.red);
				TileFloat(tile, "green", colour.green);
				TileFloat(tile, "blue", colour.blue);
			}
		}
		if (target->refID == s_hudNameID && relation == s_hudRelation) return;
		s_hudNameID = target->refID;
		s_hudRelation = relation;
		const char* actorName = target->GetName();
		if ((!actorName || !*actorName) && target->baseForm) actorName = target->baseForm->GetName();
		char text[48];
		sprintf_s(text, "%.*s", (int)kLockNameChars, actorName && *actorName ? actorName : "");
		TileString(name, "string", text);
	}

	//the bracket sits on the locked actor's chest, or on the designated one until a
	//lock, name and relation above it, range in metres under it, the acquire pulse
	//brightens it for a moment
	static void UpdateLockHud(TESObjectREFR* veh, float dt)
	{
		if (s_killTimer > 0) {
			UpdateKillHud(dt);
			return;
		}
		Actor* locked = s_lockID ? LiveActor(s_lockID) : nullptr;
		Actor* target = locked ? locked : LiveActor(s_designatedID);
		UInt8* root = HudRootTile();
		float bx, by;
		if (!target || !root || !ChestOnScreen(target, &bx, &by)) {
			HideLockHud();
			return;
		}
		UInt8* box = HudTileChild(root, "vehLockBox");
		UInt8* rng = HudTileChild(root, "vehLockRng");
		UInt8* name = HudTileChild(root, "vehLockName");
		UInt8* pip = HudTileChild(root, "vehLockPip");
		if (!s_hudLockShown) {
			s_hudLockShown = true;
			s_hudNameID = 0;
			s_hudRelation = -1;
			TileFloat(box, "visible", 1.0f);
			TileFloat(rng, "visible", 1.0f);
			TileFloat(name, "visible", 1.0f);
		}
		if (locked) UpdateLeadPip(veh, target, pip, dt);
		else HideLeadPip();
		UpdateLockName(target, RelationToPlayer(target), box, name, rng);
		TileFloat(box, "x", bx - 32.0f);
		TileFloat(box, "y", by - 32.0f);
		TileFloat(box, "alpha", 190.0f + 65.0f * s_pulse);
		TileFloat(name, "x", bx);
		TileFloat(name, "y", by - kLockNameAbove);
		TileFloat(rng, "x", bx);
		TileFloat(rng, "y", by + 36.0f);
		float m[3];
		Muzzle(veh, m);
		NiVector3 chest = target->position;
		chest.z += 80.0f;
		float dx = chest.x - m[0], dy = chest.y - m[1], dz = chest.z - m[2];
		int metres = (int)(sqrtf(dx * dx + dy * dy + dz * dz) / 70.0f + 0.5f);
		if (metres != s_hudRangeShown) {
			s_hudRangeShown = metres;
			char text[16];
			sprintf_s(text, "%dm", metres);
			TileString(rng, "string", text);
		}
	}

	static UInt8* HighlightData()
	{
		return CdeclCall<UInt8*>(kFunc_HighlightData);
	}

	static void ClearHighlights()
	{
		UInt8* data = HighlightData();
		if (!data) return;
		ThisCall(kFunc_HighlightClear, data);
		*(TESObjectREFR**)(data + 0x04) = nullptr;
		ThisCall(kFunc_NiPointerAssign, data + 0x08, (NiNode*)nullptr);
		*(UInt32*)data = 0;
	}

	static void Muzzle(TESObjectREFR* veh, float* out)
	{
		UInt8* root = GetVehicleNode(veh);
		NiAVObject* node = root ? (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
			kAddr_GetObjectByName)(root, "ProjectileNode") : nullptr;
		if (node) {
			out[0] = node->m_transformWorld.translate.x;
			out[1] = node->m_transformWorld.translate.y;
			out[2] = node->m_transformWorld.translate.z;
			return;
		}
		out[0] = veh->position.x;
		out[1] = veh->position.y;
		out[2] = veh->position.z + 300.0f;
	}

	static Actor* LiveActor(UInt32 refID)
	{
		if (!refID) return nullptr;
		TESForm* form = LookupForm(refID);
		if (!form || !form->IsActor()) return nullptr;
		Actor* actor = (Actor*)form;
		if (!actor->parentCell || actor->GetDead() || !actor->GetRefNiNode()) return nullptr;
		return actor;
	}

	static void AddHot(UInt8* data, TESObjectREFR* ref, UInt32& drawn)
	{
		if (drawn >= kMaxHighlighted || !ref || !ref->GetRefNiNode()) return;
		ThisCall(kFunc_HighlightAdd, data, ref);
		drawn++;
	}

	static bool NameSaysHot(const char* name)
	{
		if (!name) return false;
		char low[96];
		UInt32 n = 0;
		for (; name[n] && n < sizeof low - 1; n++) low[n] = (char)tolower((unsigned char)name[n]);
		low[n] = 0;
		static const char* const kHot[] = { "fire", "flame", "burn", "torch", "brazier", "furnace",
			"forge", "lava", "ember", "campfire", "pyre" };
		for (const char* w : kHot) if (strstr(low, w)) return true;
		return false;
	}

	//explosions and hot projectiles are refs while they live, fires are placed objects
	//whose model names say so, all of them read as heat sources
	static void ScanCellHeat(UInt8* data, TESObjectCELL* cell, const float* eye, UInt32& drawn, UInt32& hot)
	{
		//read under the cell's lock, the highlights are added after it
		TESObjectREFR* found[kMaxHighlighted];
		UInt32 count = 0;
		cell->RefLockEnter();
		for (auto* pn = cell->objectList.Head(); pn && drawn + count < kMaxHighlighted; pn = pn->next) {
			TESObjectREFR* r = pn->data;
			if (!r || !r->baseForm) continue;
			float dx = r->position.x - eye[0], dy = r->position.y - eye[1], dz = r->position.z - eye[2];
			if (dx * dx + dy * dy + dz * dz > kHeatRange * kHeatRange) continue;
			UInt8 t = r->typeID;
			bool hotRef = r->baseForm->typeID == kFormType_BGSExplosion
				|| t == kFormType_MissileProjectile || t == kFormType_BeamProjectile
				|| t == kFormType_FlameProjectile || t == kFormType_ContinuousBeamProjectile;
			if (!hotRef && t == kFormType_TESObjectREFR) {
				NiNode* node = r->GetRefNiNode();
				hotRef = node && NameSaysHot((const char*)node->m_blockName);
			}
			if (!hotRef) continue;
			hot++;
			found[count++] = r;
		}
		cell->RefLockLeave();
		for (UInt32 i = 0; i < count; ++i) AddHot(data, found[i], drawn);
	}

	static void ScanHeat(UInt8* data, PlayerCharacter* pc, UInt32& drawn, UInt32& hot)
	{
		TESObjectCELL* cell = pc->parentCell;
		if (!cell) return;
		float eye[3] = { pc->position.x, pc->position.y, pc->position.z };
		TES* tes = *(TES**)kAddr_TESPtr;
		GridCellArray* grid = tes && !cell->IsInterior() ? tes->gridCellArray : nullptr;
		if (!grid) {
			ScanCellHeat(data, cell, eye, drawn, hot);
			return;
		}
		for (auto it = grid->Begin(); it; ++it)
			if (*it) ScanCellHeat(data, *it, eye, drawn, hot);
	}

	//a running engine is hot, the player's own hull parks as the target instead
	static void AddRunningVehicles(UInt8* data, TESObjectREFR* own, UInt32& drawn)
	{
		for (UInt32 i = 0; i < kMaxAiSessions; i++) {
			VehicleSessionState& bank = s_aiSessions[i];
			if (!bank.driving || !bank.engineDemand.running || !bank.vehRefID) continue;
			TESForm* f = LookupForm(bank.vehRefID);
			if (!f || (!f->IsActor() && f->typeID != kFormType_TESObjectREFR)) continue;
			if ((TESObjectREFR*)f == own) continue;
			AddHot(data, (TESObjectREFR*)f, drawn);
		}
	}

	//a corpse keeps glowing for a while then drops out of the mask
	static void NoteCooling(UInt32 refID)
	{
		for (UInt32 i = 0; i < s_coolingCount; i++)
			if (s_cooling[i].refID == refID) return;
		if (s_coolingCount >= kCoolingSlots) return;
		s_cooling[s_coolingCount].refID = refID;
		s_cooling[s_coolingCount].left = kCorpseCooling;
		s_coolingCount++;
	}

	static void UpdateCooling(UInt8* data, float dt, UInt32& drawn)
	{
		for (UInt32 i = 0; i < s_coolingCount;) {
			s_cooling[i].left -= dt;
			TESForm* f = s_cooling[i].left > 0 ? LookupForm(s_cooling[i].refID) : nullptr;
			TESObjectREFR* ref = f && f->IsActor() && ((TESObjectREFR*)f)->parentCell
				? (TESObjectREFR*)f : nullptr;
			if (!ref) {
				s_cooling[i] = s_cooling[--s_coolingCount];
				continue;
			}
			AddHot(data, ref, drawn);
			i++;
		}
	}

	typedef int(__thiscall* CompositeFn)(void*, void*, BSRenderedTexture*, int, UInt8);
	static CompositeFn s_originalComposite = nullptr;

	static int __fastcall CompositeHook(void* data, void*, void* scene,
		BSRenderedTexture* mask, int arg3, UInt8 arg4)
	{
		if (s_mode != kOff && mask) {
			NiRenderedTexture* texture = mask->textures[0];
			NiDX9TextureData* rendererData = texture ? texture->textureData : nullptr;
			if (rendererData) PostFx::CaptureHeat(rendererData->GetD3DBaseTexture());
		}
		return s_originalComposite(data, scene, mask, arg3, arg4);
	}

	void Init()
	{
		//the vanilla mask returns to its pool before the finished-frame hook runs
		static CallDetour s_compositeDetour;
		if (s_compositeDetour.ReplaceCall(0x8760A9, (UInt32)CompositeHook))
			s_originalComposite = (CompositeFn)s_compositeDetour.GetOverwrittenAddr();
		else Log("thermal: heat capture site unexpected, skipped");
		static CallDetour s_postDetours[PostFx::kFrameSiteCount];
		for (UInt32 i = 0; i < PostFx::kFrameSiteCount; i++) {
			if (s_postDetours[i].ReplaceCall(PostFx::kFrameSites[i], (UInt32)PostFx::SiteHook(i)))
				PostFx::SetOriginal(i, s_postDetours[i].GetOverwrittenAddr());
			else Log("thermal: frame render site %u unexpected, skipped", i);
		}
	}

	bool Active()
	{
		return s_mode != kOff;
	}

	const char* ModeLabel()
	{
		return s_mode == kWhiteHot ? "IR WHT" : s_mode == kBlackHot ? "IR BLK" : "IR OFF";
	}

	bool LeadPipShown() { return s_pipShown; }

	UInt32 LockTargetID()
	{
		return s_mode != kOff ? s_lockID : 0;
	}

	void NoteFire(float strength)
	{
		if (s_mode == kOff || !s_cfgGlobal.thermalFireFlash) return;
		if (strength > s_flash) s_flash = strength;
	}

	//tap cycles off, white hot, black hot. the post pass owns the picture, the image
	//space palette stands in when it could not load
	void Toggle(TESObjectREFR* veh)
	{
		if (s_mode == kWhiteHot) {
			s_mode = kBlackHot;
			PlaySwitch(false);
			Log("thermal: black hot");
			return;
		}
		if (s_mode == kBlackHot) {
			Off("key");
			PlaySwitch(true);
			return;
		}
		if (!veh || !HighlightData()) return;
		if (!PostFx::Prepare()) {
			TESForm* imod = LookupForm(SharedVehicleForm(kThermalImodLow));
			if (imod && imod->typeID == kFormType_TESImageSpaceModifier)
				s_imodInstance = CdeclCall<void*>(kFunc_ApplyImod, imod, 1.0f, (void*)nullptr);
		}
		s_mode = kWhiteHot;
		s_lockID = s_designatedID = s_candidateID = 0;
		s_candidateTime = s_lockLost = s_diag = 0;
		s_flash = s_pulse = 0;
		s_coolingCount = 0;
		s_acquireCued = false;
		s_cueCooldown = 0;
		PlaySwitch(false);
		Log("thermal: white hot, post pass %s", PostFx::Ready() ? "live"
			: (s_imodInstance ? "palette fallback" : "unavailable"));
	}

	void Off(const char* why)
	{
		SilenceAudio();
		s_acquireCued = false;
		s_cueCooldown = 0;
		if (s_mode == kOff) return;
		s_mode = kOff;
		ClearHighlights();
		s_killTimer = 0;
		HideLockHud();
		PostFx::SetThermal(false, false, 0, 0);
		if (s_imodInstance) {
			CdeclCall(kFunc_RemoveImodInstance, s_imodInstance);
			s_imodInstance = nullptr;
		}
		s_lockID = s_designatedID = s_candidateID = 0;
		s_candidateTime = s_lockLost = 0;
		s_flash = s_pulse = 0;
		s_coolingCount = 0;
		Log("thermal: off (%s)", why);
	}

	void UpdateSensor(TESObjectREFR* veh, float dt)
	{
		if (MissileCamera::Active()) return;
		if (Drivables::RideControls::Pressed(Drivables::RideControls::Action::Thermal)) Toggle(veh);
		Update(veh, nullptr, false, dt);
	}

	void Update(TESObjectREFR* veh, const float* aim, bool aimValid, float dt)
	{
		if (s_mode == kOff) return;
		UInt8* data = HighlightData();
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		ProcessManager* pm = ProcessManager::Get();
		if (!data || !pc || !pm || !veh) {
			Off("no hud");
			return;
		}
		s_flash -= 5.0f * dt;
		if (s_flash < 0) s_flash = 0;
		s_pulse -= 2.0f * dt;
		if (s_pulse < 0) s_pulse = 0;
		//rebuilt every frame so a ref that left the world never outlives it here
		ThisCall(kFunc_HighlightClear, data);
		*(TESObjectREFR**)(data + 0x04) = veh;
		ThisCall(kFunc_NiPointerAssign, data + 0x08, veh->GetRefNiNode());
		*(UInt32*)data = 1;
		float m[3];
		Muzzle(veh, m);
		UInt32 drawn = 0, warm = 0, hot = 0, bestID = 0, designatedID = 0;
		bool missileCamera = MissileCamera::Active();
		float bestCos = -1.0f, designatedCos = -1.0f;
		auto iter = pm->highActors.Head();
		do {
			Actor* actor = iter->data;
			if (!actor || actor == (Actor*)pc || !actor->parentCell) continue;
			if (!actor->GetRefNiNode() || IsCombatSurrogate(actor->refID)
				|| IsRegisteredVehicleActor(actor)) continue;
			if (actor->GetDead()) {
				NoteCooling(actor->refID);
				continue;
			}
			warm++;
			//a pilot parked above a closed cabin shows as its hull, which the engine pass draws
			if (!Drivables::EnclosedAiPilot(actor->refID)) AddHot(data, actor, drawn);
			if (!aimValid || missileCamera) continue;
			NiVector3 point;
			if (!ShipWeapons::TargetPoint(actor->refID, point)) continue;
			float dx = point.x - m[0];
			float dy = point.y - m[1];
			float dz = point.z - m[2];
			float dist = sqrtf(dx * dx + dy * dy + dz * dz);
			if (dist < 1.0f || dist > kLockRange) continue;
			float c = (dx * aim[0] + dy * aim[1] + dz * aim[2]) / dist;
			bool ride = Drivables::HostileRideDriver(actor->refID);
			if (c < (ride ? kRideLockCosCone : kLockCosCone)) continue;
			if (c >= designatedCos) {
				designatedCos = c;
				designatedID = actor->refID;
			}
			if (c < bestCos || !HostileToPlayer(actor, pc)) continue;
			bestCos = c;
			bestID = actor->refID;
		} while (iter = iter->next);
		s_designatedID = designatedID;
		UpdateCooling(data, dt, drawn);
		AddRunningVehicles(data, veh, drawn);
		ScanHeat(data, pc, drawn, hot);
		if (bestID && bestID == s_candidateID) s_candidateTime += dt;
		else {
			s_candidateID = bestID;
			s_candidateTime = 0;
			s_acquireCued = false;
			if (s_targetCue == kAcquireCue) StopTargetCue();
		}
		if (s_lockID) {
			TESForm* lf = LookupForm(s_lockID);
			if (lf && lf->IsActor() && ((Actor*)lf)->GetDead()) {
				Log("thermal: target neutralized %08X", s_lockID);
				s_killID = s_lockID;
				s_killTimer = kKillShow;
				s_lockID = 0;
				s_candidateID = 0;
				bestID = 0;
				PlayTargetCue(kKillCue);
			}
		}
		if (missileCamera) s_candidateTime = s_lockLost = 0;
		else if (bestID && bestID == s_lockID) s_lockLost = 0;
		else if (s_lockID) {
			s_lockLost += dt;
			if (s_lockLost > (Drivables::HostileRideDriver(s_lockID) ? kRideLockHold : kLockHold)) {
				Log("thermal: lock lost %08X", s_lockID);
				s_lockID = 0;
				if (s_targetCue == kLockCue) StopTargetCue();
			}
		}
		if (bestID && bestID != s_lockID
			&& s_candidateTime >= (Drivables::HostileRideDriver(bestID) ? kRideLockAcquire : kLockAcquire)) {
			s_lockID = bestID;
			s_lockLost = 0;
			s_pulse = 1.0f;
			PlayTargetCue(kLockCue);
			Log("thermal: lock %08X", bestID);
			LogCombatActorState(bestID, "thermal-lock");
		}
		UpdateAcquisitionCue(missileCamera);
		PostFx::SetThermal(true, s_mode == kBlackHot, s_flash, s_pulse);
		if (missileCamera) HideLockHud();
		else UpdateLockHud(veh, dt);
		s_diag += dt;
		if (s_diag >= 2.0f) {
			s_diag = 0;
			Log("thermal: warm %u hot %u cooling %u drawn %u lock %08X designated %08X candidate %08X %.2fs post %s",
				warm, hot, s_coolingCount, drawn, s_lockID, s_designatedID, s_candidateID, s_candidateTime,
				PostFx::Ready() ? "live" : "off");
		}
	}

	bool LockAim(TESObjectREFR* veh, float* outDir)
	{
		if (s_mode == kOff || !s_lockID || !veh) return false;
		NiVector3 point;
		if (!ShipWeapons::TargetPoint(s_lockID, point)) return false;
		float m[3];
		Muzzle(veh, m);
		float dx = point.x - m[0];
		float dy = point.y - m[1];
		float dz = point.z - m[2];
		float dist = sqrtf(dx * dx + dy * dy + dz * dz);
		if (dist < 1.0f) return false;
		outDir[0] = dx / dist;
		outDir[1] = dy / dist;
		outDir[2] = dz / dist;
		return true;
	}
}
