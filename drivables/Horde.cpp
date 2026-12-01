#include "HordeBoundary.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "Horde.h"
#include "HordeImpostors.h"
#include "HordeWorkBudget.h"
#include "HordeCorpses.h"
#include "HordeDiagnostics.h"
#include "HordeView.h"
#include "HordePerformance.h"
#include "HordeRecords.h"
#include "HordeExperience.h"
#include "RideApi.h"
#include "ActorPlacementApi.h"
#include "SceneApi.h"
#include "RideNavigationAccess.h"
#include "OrganicHits.h"
#include "Traffic.h"
#include "Log.h"
#include "EngineUI.h"
#include "SpawnRetirement.h"
#include "ConfigMenu.h"
#include "nvse/GameUI.h"
#include <cmath>
#include <cstring>
#include <random>
#include <vector>

namespace Drivables::Horde
{
	//a horde arena esm carries a director quest that spawns when its Active global is 1,
	//the manager takes the arena over by writing 2 and the script stands down
	struct Arena { const char* world; const char* prefix; };
	static constexpr Arena kArenas[] = {
		{ "MojaveHorde", "MDH" },
		{ "BoulderCityHorde", "BCH" },
	};
	constexpr unsigned kArenaCount = sizeof kArenas / sizeof *kArenas;
	constexpr float kTick = 0.25f;
	constexpr unsigned kPointAttempts = 8;
	//spawn bearings stay this far off the camera axis, outside any sane field of view
	constexpr float kCameraExclusion = 1.75f;
	constexpr float kBehindSpread = 1.4f;
	constexpr UInt32 kAddr_LookupFormByEdid = 0x483A00;

	struct Globals
	{
		TESGlobal* active = nullptr;
		TESGlobal* alive = nullptr;
		TESGlobal* kills = nullptr;
		TESGlobal* wave = nullptr;
		TESGlobal* targetMin = nullptr;
		TESGlobal* targetMax = nullptr;
		TESGlobal* waveSeconds = nullptr;
		TESGlobal* spawnNear = nullptr;
		TESGlobal* spawnFar = nullptr;
		TESGlobal* recycleDistance = nullptr;
		TESGlobal* impostorCount = nullptr;
		TESGlobal* ringDistance = nullptr;
		TESGlobal* impostorSpeed = nullptr;
		TESGlobal* spriteDistance = nullptr;
		TESGlobal* meshBudget = nullptr;
	};

	static int s_arena = -1;
	static bool s_challenge = false;
	static unsigned s_epoch = 0;
	static unsigned s_runSerial = 0;
	static bool s_wiping = false;
	static bool s_updating = false;
	static bool s_stopping = false;
	static float s_clearTime = 0;
	static TESForm* s_world = nullptr;
	static TESForm* s_pool = nullptr;
	static Globals s_globals;
	static std::vector<UInt32> s_ghouls;
	static float s_tick = 0, s_waveTime = 0, s_statusTimer = 0;
	static NiVector3 s_lastPlayer = {};
	static bool s_lastPlayerValid = false;
	static unsigned s_spawned = 0, s_recycled = 0, s_placeFailures = 0;
	static std::mt19937 s_rng{ 0x6870u };

	static TESForm* FormByEdid(const char* prefix, const char* name)
	{
		char edid[64];
		snprintf(edid, sizeof edid, "%s%s", prefix, name);
		return ((TESForm*(__cdecl*)(const char*))kAddr_LookupFormByEdid)(edid);
	}

	static TESGlobal* GlobalByEdid(const char* prefix, const char* name)
	{
		TESForm* form = FormByEdid(prefix, name);
		return form && form->typeID == kFormType_TESGlobal ? (TESGlobal*)form : nullptr;
	}

	static float Value(TESGlobal* global, float fallback)
	{
		return global && std::isfinite(global->data) ? global->data : fallback;
	}

	static bool CurrentRun(unsigned epoch, unsigned run)
	{
		return epoch == s_epoch && run == s_runSerial && s_arena >= 0
			&& s_globals.active && s_globals.active->data == 2.0f;
	}

	static bool Resolve(int arena)
	{
		const Arena& a = kArenas[arena];
		s_world = FormByEdid(a.world, "");
		s_pool = FormByEdid(a.prefix, "Ghouls");
		s_globals.active = GlobalByEdid(a.prefix, "Active");
		s_globals.alive = GlobalByEdid(a.prefix, "Alive");
		s_globals.kills = GlobalByEdid(a.prefix, "Kills");
		s_globals.wave = GlobalByEdid(a.prefix, "Wave");
		s_globals.targetMin = GlobalByEdid(a.prefix, "TargetMin");
		s_globals.targetMax = GlobalByEdid(a.prefix, "TargetMax");
		s_globals.waveSeconds = GlobalByEdid(a.prefix, "WaveSeconds");
		s_globals.spawnNear = GlobalByEdid(a.prefix, "SpawnNear");
		s_globals.spawnFar = GlobalByEdid(a.prefix, "SpawnFar");
		s_globals.recycleDistance = GlobalByEdid(a.prefix, "RecycleDistance");
		s_globals.impostorCount = GlobalByEdid(a.prefix, "ImpostorCount");
		s_globals.ringDistance = GlobalByEdid(a.prefix, "RingDistance");
		s_globals.impostorSpeed = GlobalByEdid(a.prefix, "ImpostorSpeed");
		s_globals.spriteDistance = GlobalByEdid(a.prefix, "SpriteDistance");
		s_globals.meshBudget = GlobalByEdid(a.prefix, "MeshBudget");
		return s_world && s_world->typeID == kFormType_TESWorldSpace && s_pool
			&& s_globals.active && s_globals.alive;
	}

	static void Leave(const char* why)
	{
		if (s_arena < 0) return;
		unsigned epoch = s_epoch, run = s_runSerial;
		Log("horde: leaving %s (%s) spawned %u recycled %u placement failures %u",
			kArenas[s_arena].world, why, s_spawned, s_recycled, s_placeFailures);
		if (s_arena == 0) StopChallenge();
		else if (s_globals.active && s_globals.active->data == 2.0f) s_globals.active->data = 1.0f;
		if (epoch != s_epoch || run != s_runSerial) return;
		HordeImpostors::Clear();
		HordeWorkBudget::Reset();
		HordeView::Reset();
		HordeDiagnostics::SetActive(false);
		HordePerformance::Reset();
		HordeCorpses::Clear();
		if (epoch != s_epoch || run != s_runSerial) return;
		s_arena = -1;
		s_ghouls.clear();
		s_waveTime = 0;
	}

	static int ArenaForWorld(TESWorldSpace* world)
	{
		if (!world) return -1;
		for (unsigned i = 0; i < kArenaCount; i++) {
			TESForm* form = FormByEdid(kArenas[i].world, "");
			if (form == (TESForm*)world) return (int)i;
		}
		return -1;
	}

	static float CameraYaw(PlayerCharacter* pc)
	{
		//main NiCamera world rotation at +0x68, the view axis is column 0
		UInt8* scene = *(UInt8**)0x11DEB7C;
		UInt8* camera = scene ? *(UInt8**)(scene + 0xAC) : nullptr;
		if (camera) {
			const float* m = (const float*)(camera + 0x68);
			float fx = m[0], fy = m[3];
			if (std::isfinite(fx) && std::isfinite(fy) && fx * fx + fy * fy > 1e-4f)
				return atan2f(fy, fx);
		}
		//actor heading is clockwise from +y, the camera axis is measured from +x
		return 1.5707963f - pc->rotation.z;
	}

	static bool PickPoint(PlayerCharacter* pc, NiVector3& out)
	{
		float nearest = Value(s_globals.spawnNear, 500.0f);
		float farthest = Value(s_globals.spawnFar, 900.0f);
		if (farthest < nearest + 50.0f) farthest = nearest + 50.0f;
		float cameraYaw = CameraYaw(pc);
		std::uniform_real_distribution<float> spread(-kBehindSpread, kBehindSpread);
		std::uniform_real_distribution<float> range(nearest, farthest);
		for (unsigned attempt = 0; attempt < kPointAttempts; attempt++) {
			float bearing = cameraYaw + 3.1415927f + spread(s_rng);
			float away = bearing - cameraYaw;
			while (away > 3.1415927f) away -= 6.2831853f;
			while (away < -3.1415927f) away += 6.2831853f;
			if (fabsf(away) < kCameraExclusion) continue;
			float distance = range(s_rng);
			NiVector3 at = { pc->position.x + cosf(bearing) * distance,
				pc->position.y + sinf(bearing) * distance, pc->position.z };
			if (!HordeBoundary::AllowsSpawn(at.x,at.y)) continue;
			if (!HordeWorkBudget::TakeProbe(true)) return false;
			if (!Traffic::GroundSnap(at, pc->position.z)) continue;
			if (fabsf(at.z - pc->position.z) > 400.0f) continue;
			out = at;
			return true;
		}
		s_placeFailures++;
		return false;
	}

	static Actor* ResolveGhoul(UInt32 refID)
	{
		TESForm* form = LookupForm(refID);
		if (!form || form->typeID != kFormType_Creature) return nullptr;
		Actor* actor = (Actor*)form;
		if (actor->IsDeleted() || actor->GetDisabled() || !actor->parentCell) return nullptr;
		return actor;
	}

	static unsigned Prune()
	{
		unsigned alive = 0;
		for (size_t i = 0; i < s_ghouls.size();) {
			Actor* actor = ResolveGhoul(s_ghouls[i]);
			if (!actor || actor->GetDead()) {
				if (actor) HordeCorpses::Track(s_ghouls[i]);
				s_ghouls[i] = s_ghouls.back();
				s_ghouls.pop_back();
				continue;
			}
			alive++;
			i++;
		}
		return alive;
	}

	//a far ghoul swaps places with the nearest impostor inside the ring: the impostor
	//takes the ghoul's spot in the sea, the ghoul takes the impostor's spot up close
	static unsigned Recycle(PlayerCharacter* pc, unsigned budget)
	{
		unsigned epoch = s_epoch, run = s_runSerial;
		float limit = Value(s_globals.recycleDistance, 2500.0f);
		float ring = Value(s_globals.ringDistance, 1200.0f);
		unsigned moved = 0;
		for (size_t i = 0; i < s_ghouls.size(); ++i) {
			if (moved >= budget) break;
			pc = PlayerCharacter::GetSingleton();
			if (!pc || !pc->parentCell || (TESForm*)pc->parentCell->worldSpace != s_world) break;
			UInt32 refID = s_ghouls[i];
			Actor* actor = ResolveGhoul(refID);
			if (!actor || actor->GetDead()) continue;
			float dx = actor->position.x - pc->position.x, dy = actor->position.y - pc->position.y;
			if (dx * dx + dy * dy < limit * limit) continue;
			if (!HordeWorkBudget::TakeActor()) break;
			NiVector3 at;
			float heading = 0;
			if (HordeImpostors::TakeNearest(ring, at, heading)) {
				HordeImpostors::Add(actor->position, actor->rotation.z);
				actor->rotation.z = heading;
			}
			else if (!PickPoint(pc, at)) break;
			TeleportActor(actor, at);
			if (!CurrentRun(epoch, run)) return moved;
			moved++;
			s_recycled++;
			if (s_recycled <= 20)
				Log("horde: recycled %08X from %.0f units to %.0f/%.0f/%.0f", refID,
					sqrtf(dx * dx + dy * dy), at.x, at.y, at.z);
		}
		return moved;
	}

	//a real ghoul this far from the player can trade places with a struck impostor
	constexpr float kSwapDistance = 300.0f;
	constexpr float kFootStandoff = 160.0f, kVehicleStandoff = 240.0f;
	//each clawing body takes this share of a ride's full condition per second, ten of them
	//wreck a ride that sits still in the mob for about forty seconds
	constexpr float kClawSharePerSecond = 0.0025f;
	//one claw is heard every kClawSoundGap to kClawSoundGap * 2 seconds while any are at it
	constexpr float kClawSoundGap = 0.22f;
	static float s_clawSound = 0;
	//a ride's outline for the impostors: a capsule kRideHalfLength either side of its centre
	constexpr float kRideHalfLength = 110.0f, kRideRadius = 85.0f;
	//each swap ends in a ragdoll death and a fresh ghoul placed to replace it, so swaps are
	//metered at kSwapsPerSecond with a burst of kSwapBurst
	constexpr float kSwapsPerSecond = 6.0f, kSwapBurst = 3.0f;
	constexpr unsigned kSwapsPerFrame = 3;
	static float s_swapTokens = kSwapBurst;

	static unsigned Swappable(PlayerCharacter* pc, float dt)
	{
		s_swapTokens += dt * kSwapsPerSecond;
		if (s_swapTokens > kSwapBurst) s_swapTokens = kSwapBurst;
		unsigned allowed = (unsigned)s_swapTokens;
		if (allowed > kSwapsPerFrame) allowed = kSwapsPerFrame;
		if (!allowed) return 0;
		unsigned count = 0;
		for (UInt32 refID : s_ghouls) {
			Actor* actor = ResolveGhoul(refID);
			if (!actor || actor->GetDead()) continue;
			float dx = actor->position.x - pc->position.x, dy = actor->position.y - pc->position.y;
			if (dx * dx + dy * dy > kSwapDistance * kSwapDistance && ++count == allowed) break;
		}
		return count;
	}

	//an impostor the ride ran into becomes real on the spot, taking the place of the
	//farthest real ghoul so the ride's own collision does the hitting
	static void Ram(PlayerCharacter* pc)
	{
		unsigned epoch = s_epoch, run = s_runSerial;
		NiVector3 at;
		float heading = 0;
		while (HordeImpostors::TakeContact(at, heading)) {
			pc = PlayerCharacter::GetSingleton();
			if (!pc || !pc->parentCell || (TESForm*)pc->parentCell->worldSpace != s_world) return;
			Actor* farthest = nullptr;
			float farthestDistance = kSwapDistance * kSwapDistance;
			for (UInt32 refID : s_ghouls) {
				Actor* actor = ResolveGhoul(refID);
				if (!actor || actor->GetDead()) continue;
				float dx = actor->position.x - pc->position.x, dy = actor->position.y - pc->position.y;
				float d2 = dx * dx + dy * dy;
				if (d2 > farthestDistance) { farthestDistance = d2; farthest = actor; }
			}
			if (!farthest) continue;
			HordeImpostors::Add(farthest->position, farthest->rotation.z);
			farthest->rotation.z = heading;
			TeleportActor(farthest, at);
			if (!CurrentRun(epoch, run)) return;
			s_swapTokens -= 1.0f;
			s_recycled++;
		}
	}

	//a real ghoul is born where an impostor crossed the ring, else behind the camera
	static unsigned Spawn(PlayerCharacter* pc, unsigned wanted)
	{
		unsigned epoch = s_epoch, run = s_runSerial;
		unsigned made = 0;
		float ring = Value(s_globals.ringDistance, 1200.0f);
		while (made < wanted && HordeWorkBudget::TakeActor()) {
			pc = PlayerCharacter::GetSingleton();
			if (!pc || !pc->parentCell || (TESForm*)pc->parentCell->worldSpace != s_world) break;
			NiVector3 at;
			float heading = 0;
			bool promoted = HordeImpostors::TakeNearest(ring, at, heading);
			if (!promoted && !PickPoint(pc, at)) break;
			TESObjectREFR* ref = ((TESObjectREFR*(__cdecl*)(TESObjectREFR*, TESForm*, UInt32, UInt32, UInt32, float))
				kAddr_PlaceAtMe)(pc, s_pool, 1, 0, 0, 0);
			if (!CurrentRun(epoch, run)) return made;
			if (!ref || !ref->IsActor()) {
				Log("horde: PlaceAtMe of the pool returned %p", ref);
				break;
			}
			UInt32 refID = ref->refID;
			s_ghouls.push_back(refID);
			made++;
			s_spawned++;
			if (promoted) ref->rotation.z = heading;
			TeleportActor((Actor*)ref, at);
			if (!CurrentRun(epoch, run)) return made;
			if (s_spawned <= 20)
				Log("horde: spawned %08X at %.0f/%.0f/%.0f (%u tracked)", refID, at.x, at.y, at.z,
					(unsigned)s_ghouls.size());
		}
		return made;
	}

	static void Refill(PlayerCharacter* pc)
	{
		unsigned epoch = s_epoch, run = s_runSerial;
		unsigned alive = Prune();
		Recycle(pc, HordeWorkBudget::ActorsLeft());
		if (!CurrentRun(epoch, run)) return;
		pc = PlayerCharacter::GetSingleton();
		if (!pc || !pc->parentCell || (TESForm*)pc->parentCell->worldSpace != s_world) return;
		float waveSeconds = Value(s_globals.waveSeconds, 45.0f);
		if (waveSeconds < 1.0f) waveSeconds = 1.0f;
		unsigned wave = (unsigned)(s_waveTime / waveSeconds);
		unsigned target = (unsigned)Value(s_globals.targetMin, 20.0f) + wave * 5;
		unsigned cap = (unsigned)Value(s_globals.targetMax, 50.0f);
		if (target > cap) target = cap;
		if (alive < target) alive += Spawn(pc, target - alive);
		if (CurrentRun(epoch, run)) s_globals.alive->data = (float)alive;
	}

	bool Active()
	{
		return s_arena >= 0;
	}

	static void Stop(bool keepPoses)
	{
		if (s_stopping) return;
		s_stopping = true;
		struct Guard {
			~Guard() { s_stopping = false; }
		} guard;
		unsigned epoch = s_epoch;
		s_challenge = false;
		if (s_arena != 0) {
			if (s_arena < 0) HordeImpostors::Clear(keepPoses);
			return;
		}
		HordePerformance::Reset();
		if (s_globals.active) s_globals.active->data = 0;
		if (s_globals.alive) s_globals.alive->data = 0;
		//retirement can dispatch callbacks; detach ownership before touching actors
		std::vector<UInt32> retired;
		retired.swap(s_ghouls);
		HordeImpostors::Clear(keepPoses);
		HordeWorkBudget::Reset();
		HordeView::Reset();
		HordeDiagnostics::SetActive(false);
		HordeCorpses::Clear();
		for (UInt32 id : retired) {
			if (epoch != s_epoch) return;
			TESForm* form = LookupForm(id);
			Actor* actor = form && form->typeID == kFormType_Creature ? (Actor*)form : nullptr;
			if (actor && !actor->IsDeleted()) SafeDeleteSpawnedRef(actor);
		}
		if (epoch != s_epoch) return;
		s_waveTime = s_tick = s_statusTimer = s_clawSound = 0;
		s_swapTokens = kSwapBurst;
		s_lastPlayerValid = false;
	}

	void StopChallenge()
	{
		Stop(false);
	}

	bool StartChallenge()
	{
		if (s_stopping) return false;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !pc->parentCell || ArenaForWorld(pc->parentCell->worldSpace) != 0) return false;
		unsigned epoch = s_epoch;
		Stop(true);
		if (epoch != s_epoch) return false;
		if (!Resolve(0) || !s_globals.kills) return false;
		if (!HordeExperience::InitHooks()) return false;
		s_arena = 0; s_challenge = true;
		++s_runSerial; s_clearTime=0;
		s_globals.active->data = 2;
		s_globals.alive->data = s_globals.kills->data = 0;
		if (s_globals.wave) s_globals.wave->data = 0;
		s_spawned = s_recycled = s_placeFailures = 0;
		return true;
	}

	void ChallengeScore(unsigned& kills, unsigned& wave, unsigned& alive)
	{
		if (s_arena != 0 || !s_challenge) return;
		auto count = [](TESGlobal* global) { float n = Value(global, 0); return n > 0 ? (unsigned)(n < HordeRecords::kMaxKills ? n : HordeRecords::kMaxKills) : 0u; };
		kills = count(s_globals.kills); wave = count(s_globals.wave) + 1; alive = count(s_globals.alive);
		unsigned squashed = HordeImpostors::Squashed();
		kills = squashed > HordeRecords::kMaxKills - kills ? HordeRecords::kMaxKills : kills + squashed;
	}

	void Reset()
	{
		HordePerformance::Reset();
		++s_epoch;
		//world reset drops old-save bindings, never disables actors during the load window
		s_arena = -1; s_challenge = false;
		s_ghouls.clear(); s_world = s_pool = nullptr; s_globals = {};
		s_waveTime = s_tick = s_statusTimer = s_clawSound = 0;
		s_lastPlayerValid = false; s_swapTokens = kSwapBurst;
		HordeImpostors::Clear();
		HordeCorpses::Reset();
		HordeWorkBudget::Reset();
		HordeView::Reset();
		HordeDiagnostics::Reset();
	}

	void Element(HordeElementPolicy::Kind kind)
	{
		static bool casting=false;
		if (casting || s_arena!=0 || !s_challenge) return;
		PlayerCharacter* pc=PlayerCharacter::GetSingleton();
		if (!pc) return;
		NiVector3 centre=pc->position;
		TESForm* form=FormByEdid("DrvHorde",kind==HordeElementPolicy::Cryo ? "CryoSpell" : "PyroSpell");
		if (!form || form->typeID!=kFormType_SpellItem) {
			Log("horde element: missing spell %u",(unsigned)kind);
			return;
		}
		UInt32 spellID=form->refID;
		casting=true;
		unsigned epoch=s_epoch, run=s_runSerial, actors=0;
		std::vector<UInt32> victims=s_ghouls;
		unsigned crowd=HordeImpostors::Element(centre,kind);
		for (UInt32 id:victims) {
			if (epoch!=s_epoch || run!=s_runSerial || !s_challenge) break;
			Actor* actor=ResolveGhoul(id);
			if (!actor || actor->GetDead() || !actor->GetRefNiNode()) continue;
			if (!HordeElementPolicy::Near(actor->position.x-centre.x,actor->position.y-centre.y,actor->position.z-centre.z)) continue;
			TESForm* spell=LookupForm(spellID);
			if (!spell || spell->typeID!=kFormType_SpellItem) break;
			++actors;
			//0x815740 CastSpellImmediate; self-range avoids touch-target selection. engine owns expiry/recovery.
			actor->magicCaster.CastSpell(&((SpellItem*)spell)->magicItem,false,&actor->magicTarget,1,false);
		}
		casting=false;
		Log("horde element: %s affected %u actors %u impostors",kind==HordeElementPolicy::Cryo ? "cryo" : "pyro",actors,crowd);
	}

	void Wipeout()
	{
		if (s_wiping || s_arena!=0 || !s_challenge) return;
		s_wiping=true;
		unsigned epoch=s_epoch, run=s_runSerial;
		std::vector<UInt32> victims=s_ghouls;
		unsigned sprites=HordeImpostors::Wipeout(), actors=0;
		s_clearTime=3;
		for (UInt32 id:victims) {
			if (epoch!=s_epoch || run!=s_runSerial || !s_challenge) break;
			Actor* actor=ResolveGhoul(id);
			if (!actor || actor->GetDead()) continue;
			float health=actor->avOwner.GetActorValue(kAVCode_Health);
			if (!std::isfinite(health)) continue;
			++actors;
			if (ActorHitData* hit = actor->baseProcess ? actor->baseProcess->GetHitData() : nullptr)
				hit->projectile = nullptr;
			//sdk signed damage delta; native death retains the horde script and xp filter.
			actor->DamageActorValue(kAVCode_Health,-(std::fabs(health)+1000),PlayerCharacter::GetSingleton());
		}
		s_wiping=false;
		Log("horde: wipeout %u impostors %u actors",sprites,actors);
	}

	void Update(float dt)
	{
		if (s_updating) return;
		s_updating = true;
		struct Guard {
			~Guard() { s_updating = false; }
		} guard;
		unsigned epoch = s_epoch, run = s_runSerial;
		if (!std::isfinite(dt) || dt <= 0) {
			HordePerformance::Pause();
			return;
		}
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		if (!ui || ui->currentMode != 1 || ui->pipBoyMode || ConsoleIsOpen() || ConfigMenu::IsOpen()) {
			HordePerformance::Pause();
			return;
		}
		HordePerformance::Frame performance(CurrentRun(epoch, run));
		HordeDiagnostics::SetActive(CurrentRun(epoch, run));
		HordeDiagnostics::Update(dt);
		HordeWorkBudget::Begin(dt);
		if (CurrentRun(epoch, run)) {
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (!pc || !pc->parentCell || (TESForm*)pc->parentCell->worldSpace != s_world) {
				Leave("left the worldspace");
				return;
			}
			HordeView::Capture();
			HordeCorpses::Update(dt);
			if (!CurrentRun(epoch, run)) return;
		}
		if (s_challenge && s_clearTime>0) { s_clearTime-=dt; return; }
		if (s_arena >= 0 && s_globals.active && s_globals.active->data == 2.0f) {
			HordeImpostors::Params params;
			params.count = (unsigned)Value(s_globals.impostorCount, 300.0f);
			params.ring = Value(s_globals.ringDistance, 1200.0f);
			params.speed = Value(s_globals.impostorSpeed, 330.0f);
			params.spriteDistance = Value(s_globals.spriteDistance, params.spriteDistance);
			params.meshBudget = (unsigned)Value(s_globals.meshBudget, (float)params.meshBudget);
			if (PlayerCharacter* pc = PlayerCharacter::GetSingleton()) {
				//the ride is the obstacle while mounted, the walker's own body otherwise
				params.obstacleX = pc->position.x;
				params.obstacleY = pc->position.y;
				params.obstacleVehicle = GetPlayerVehicle();
				params.swaps = params.obstacleVehicle ? Swappable(pc, dt) : 0;
				params.obstacleRadius = params.obstacleVehicle ? kRideRadius : 40.0f;
				TESForm* ride = params.obstacleVehicle ? LookupForm(params.obstacleVehicle) : nullptr;
				if (ride && ride->GetIsReference()) {
					TESObjectREFR* ref = (TESObjectREFR*)ride;
					params.obstacleX = ref->position.x;
					params.obstacleY = ref->position.y;
					//the session heading, a hull's own rotation sits a quarter turn off its nose
					RideNavigationAccess::Vehicle bank = RideNavigationAccess::ReadVehicle(params.obstacleVehicle);
					float heading = bank.found ? bank.heading : ref->rotation.z;
					params.obstacleForwardX = sinf(heading);
					params.obstacleForwardY = cosf(heading);
					params.obstacleHalfLength = kRideHalfLength;
				}
				float mx = pc->position.x - s_lastPlayer.x, my = pc->position.y - s_lastPlayer.y;
				float moved = sqrtf(mx * mx + my * my);
				params.obstacleSpeed = s_lastPlayerValid ? moved / dt : 0;
				if (moved > 1e-3f) {
					params.obstacleDirX = mx / moved;
					params.obstacleDirY = my / moved;
				}
				params.standoff = params.obstacleVehicle ? kVehicleStandoff : kFootStandoff;
				s_lastPlayer = pc->position;
				s_lastPlayerValid = true;
			}
			HordeImpostors::Update(dt, params);
			if (!CurrentRun(epoch, run)) return;
			if (PlayerCharacter* pc = PlayerCharacter::GetSingleton()) Ram(pc);
			if (!CurrentRun(epoch, run)) return;
			NiVector3 clawAt;
			unsigned clawing = HordeImpostors::Clawing(clawAt);
			s_clawSound -= dt;
			if (clawing && params.obstacleVehicle) {
				DamagePlayerVehicleShare(clawing * kClawSharePerSecond * dt);
				if (!CurrentRun(epoch, run)) return;
				if (s_clawSound <= 0) {
					s_clawSound = kClawSoundGap * (1.0f + (float)(s_rng() % 100) / 100.0f);
					OrganicHits::Claw(clawAt);
				}
			}
			if (!CurrentRun(epoch, run)) return;
			if (PlayerCharacter* pc = PlayerCharacter::GetSingleton()) Refill(pc);
			if (!CurrentRun(epoch, run)) return;
		}
		s_tick += dt;
		if (s_tick < kTick) return;
		float elapsed = s_tick;
		s_tick = 0;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !pc->parentCell) {
			Leave("no player cell");
			return;
		}
		TESWorldSpace* world = pc->parentCell->worldSpace;
		if (s_arena >= 0 && (TESForm*)world != s_world) {
			Leave("left the worldspace");
			return;
		}
		if (s_arena < 0) {
			int arena = ArenaForWorld(world);
			if (arena < 0) return;
			if (!Resolve(arena)) {
				Log("horde: %s records did not resolve, script keeps the arena", kArenas[arena].world);
				return;
			}
			s_arena = arena;
			if (arena == 0 && !s_challenge) s_globals.active->data = 0;
			s_ghouls.clear();
			s_waveTime = 0;
			s_spawned = s_recycled = s_placeFailures = 0;
			Log("horde: managing %s, active %.0f target %.0f..%.0f wave %.0fs spawn %.0f..%.0f recycle %.0f",
				kArenas[arena].world, s_globals.active->data, Value(s_globals.targetMin, 20.0f),
				Value(s_globals.targetMax, 50.0f), Value(s_globals.waveSeconds, 45.0f),
				Value(s_globals.spawnNear, 500.0f), Value(s_globals.spawnFar, 900.0f),
				Value(s_globals.recycleDistance, 2500.0f));
		}
		float active = s_globals.active->data;
		if (active == 1.0f) s_globals.active->data = active = 2.0f;

		if (active != 2.0f) {
			s_globals.alive->data = (float)Prune();
			return;
		}
		s_waveTime += elapsed;
		float waveSeconds = Value(s_globals.waveSeconds, 45.0f);
		if (waveSeconds < 1.0f) waveSeconds = 1.0f;
		unsigned wave = (unsigned)(s_waveTime / waveSeconds);
		unsigned target = (unsigned)Value(s_globals.targetMin, 20.0f) + wave * 5;
		unsigned cap = (unsigned)Value(s_globals.targetMax, 50.0f);
		if (target > cap) target = cap;
		if (s_globals.wave) s_globals.wave->data = (float)wave;
		unsigned alive = Prune();
		s_globals.alive->data = (float)alive;
		s_statusTimer += elapsed;
		if (s_statusTimer >= 5.0f) {
			s_statusTimer = 0;
			Log("horde: alive %u target %u wave %u tracked %u spawned %u recycled %u placement failures %u impostors %u",
				alive, target, wave, (unsigned)s_ghouls.size(), s_spawned, s_recycled, s_placeFailures,
				HordeImpostors::Count());
		}
	}
}
