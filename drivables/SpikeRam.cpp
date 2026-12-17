#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "SpikeRam.h"
#include "JourneyPair.h"
#include "src/RideImpact.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "HungParts.h"
#include "internal/havok.h"
#include "../dynamics/TumbleCore.h"
#include "../dynamics/SkidMarks.h"
#include "CoreState.h"
#include "HavokBodyApi.h"
#include "RunOverPush.h"
#include "RaceActorCollision.h"
#include "SeatOccupancy.h"
#include "VehicleCombat.h"
#include "audio/CueApi.h"
#include "Log.h"
#include <cmath>
#include <cstdlib>

namespace Drivables::SpikeRam {
	constexpr UInt32 kCellHavokWorld = 0x4543C0;
	constexpr unsigned kWatched = 16;
	constexpr float kWatchSeconds = 1.5f;
	//limb condition points per unit of ram speed, a limb cripples at 100
	constexpr float kMaimPerSpeed = 0.08f;
	//health the spikes take per unit of ram speed, over the blunt hit every car deals
	constexpr float kWoundPerSpeed = 0.5f;
	//a hub spike cuts for less than the ram but takes the leg it meets outright
	constexpr float kSlashPerSpeed = 0.3f;
	constexpr float kSwipeLaunch = 3.0f;
	constexpr float kSecondLimbSpeed = 600.0f;
	constexpr float kBurstSpeed = 1000.0f;
	//a grinder takes this much health per unit of speed and this many limbs from whoever it kills
	constexpr float kGrindPerSpeed = 1.5f;
	constexpr unsigned kGrindLimbs = 4;
	//the rim speed of a turning blade, added to the car's own
	constexpr float kBladeSpeed = 650.0f;
	constexpr float kCutLaunch = 2.0f;
	//a blade cuts again after this long on a body still against it
	constexpr float kCutSeconds = 0.5f;
	constexpr char kSplatFolder[] = "Data\\Sound\\fx\\drivables\\gore\\splat\\";
	constexpr char kCrunchFolder[] = "Data\\Sound\\fx\\drivables\\gore\\crunch\\";

	struct Watched {
		JourneyPair::Identity victim, attacker;
		bool playerSide = false;
		UInt32 vehicle = 0;
		UInt8 end = 0;
		float speed = 0;
		float left = 0;
		bool maimed = false;
		bool grind = false;
	};

	static Watched s_watched[kWatched];

	static JourneyPair::Identity Identity(Actor* actor)
	{
		return actor && actor->baseForm ? JourneyPair::Capture(actor->refID, actor->baseForm->refID) : JourneyPair::Identity{};
	}

	static Actor* Victim(const Watched& hit)
	{
		auto* ref = JourneyPair::Resolve(hit.victim);
		if (!ref || !ref->IsActor() || ref->GetDisabled()) return nullptr;
		auto* actor = static_cast<Actor*>(ref);
		return RideImpact::Protected(actor, hit.vehicle, hit.playerSide) ? nullptr : actor;
	}

	static Actor* Attacker(const Watched& hit)
	{
		auto* ref = JourneyPair::Resolve(hit.attacker);
		return ref && ref->IsActor() ? static_cast<Actor*>(ref) : nullptr;
	}

	static void Wound(const Watched& hit)
	{
		bool side = hit.end == HungParts::kSide;
		Actor* victim = Victim(hit);
		if (!victim || victim->GetDead()) return;
		float health = hit.speed * (side ? kSlashPerSpeed : hit.grind ? kGrindPerSpeed
																	  : kWoundPerSpeed),
			  points = side || hit.grind ? 100.0f : hit.speed * kMaimPerSpeed;
		points = points < 20.0f ? 20.0f : points > 100.0f ? 100.0f
														  : points;
		UInt32 leg = rand() & 1 ? kAVCode_LeftMobilityCondition : kAVCode_RightMobilityCondition;
		Log("spike ram: %08X (%s) %s %.0f, leg %u maimed %.0f at speed %.0f", hit.victim.id, victim->GetName(), side ? "slashed" : hit.grind ? "ground"
																																			 : "wounded",
			health, leg, points, hit.speed);
		NiVector3 at = victim->position;
		PlayRandomFromFolder(kSplatFolder, 1.0f, &at);
		victim = Victim(hit);
		if (!victim || victim->GetDead()) return;
		victim->DamageActorValue(leg, -points, Attacker(hit));
		victim = Victim(hit);
		if (victim && !victim->GetDead() && victim->baseProcess) victim->DamageHealthAndFatigue(health, 0, Attacker(hit));
		Watch("a spike wound");
	}

	void Watch(const char* pass)
	{
#if DRIVABLES_BUILD_MODE == 0
		static SInt32 s_last = 0;
		static const char* s_lastPass = "nothing";
		static UInt32 s_lines = 0, s_frame = 0;
		++s_frame;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		TESObjectCELL* cell = player ? player->parentCell : nullptr;
		//0x4543C0 = TESObjectCELL::GetHavokWorld
		bhkWorld* world = cell ? ThisCall<bhkWorld*>(kCellHavokWorld, cell) : nullptr;
		UInt8* simulation = world ? (UInt8*)world->refObject : nullptr;
		if (!simulation) return;
		//0x94 counts the world's open critical operations, 0x8C the operations queued behind them
		SInt32 count = *(SInt32*)(simulation + 0x94);
		if (count != s_last && s_lines < 200) {
			++s_lines;
			Log("lock watch: world %08X count %d after %s, it was %d after %s, %d queued, sample %u, thread %u", (UInt32)simulation, count, pass, s_last,
				s_lastPass, *(SInt32*)(simulation + 0x8C), s_frame, GetCurrentThreadId());
		}
		s_last = count;
		s_lastPass = pass;
#endif
	}

	static bool Sever(const Watched& hit, Actor* victim, UInt32 part, bool burst)
	{
		auto ready = [](Actor* actor) {
			if (!actor || !actor->GetDead() || !actor->GetRefNiNode()) return false;
			TESObjectCELL* cell = actor->parentCell;
			bhkWorld* world = cell && cell->IsAttached() ? ThisCall<bhkWorld*>(kCellHavokWorld, cell) : nullptr;
			return world && world->refObject;
		};
		if (!ready(victim)) return false;
		//0x573090 = the limb is already off, 0x87f3d0 = the actor is essential
		if (ThisCall<bool>(0x573090, victim, (char)part) || ThisCall<bool>(0x87F3D0, victim) || victim->GetIsChildSize(false)) return false;
		TESActorBase* base = victim->baseForm && victim->IsActor() ? (TESActorBase*)victim->baseForm : nullptr;
		BGSBodyPartData* data = base ? base->GetBodyPartData() : nullptr;
		BGSBodyPart* limb = data ? data->bodyParts[part] : nullptr;
		MiddleHighProcess* process = victim->baseProcess && !victim->baseProcess->processLevel ? (MiddleHighProcess*)victim->baseProcess : nullptr;
		if (!limb || !process || !(limb->flags & (BGSBodyPart::kFlags_Severable | BGSBodyPart::kFlags_Explodable))) return false;
		NiNode* node = process->limbNodes[part];
		if (!node || (node->m_flags & 1)) return false;
		bool explode = (limb->flags & BGSBodyPart::kFlags_Explodable) && (burst || !(limb->flags & BGSBodyPart::kFlags_Severable));
		//0x572fc0 records the limb as gone, 0x8b52a0 is the engine's own dismemberment with its gore, cap and loose limb
		UInt32 actorValue = limb->actorValue;
		ThisCall(0x572FC0, victim, part, 0, 1, part, (UInt32)explode);
		victim = Victim(hit);
		if (!ready(victim) || victim->baseProcess != process || process->limbNodes[part] != node) return false;
		ThisCall(0x8B52A0, victim, actorValue, part, (UInt32)explode, 1, 1, 0);
		return true;
	}

	static void Butcher(const Watched& hit)
	{
		constexpr UInt32 kLimbs = BGSBodyPartData::eBodyPart_Weapon;
		unsigned wanted = hit.grind ? kGrindLimbs : hit.speed >= kSecondLimbSpeed ? 2
																				  : 1,
				 taken = 0, count = 0;
		bool burst = hit.grind || hit.speed >= kBurstSpeed;
		UInt32 order[kLimbs + 2];
		//a hub spike passes at leg height
		if (hit.end == HungParts::kSide) {
			bool left = rand() & 1;
			order[count++] = left ? BGSBodyPartData::eBodyPart_LeftLeg1 : BGSBodyPartData::eBodyPart_RightLeg1;
			order[count++] = left ? BGSBodyPartData::eBodyPart_RightLeg1 : BGSBodyPartData::eBodyPart_LeftLeg1;
		}
		UInt32 first = rand() % kLimbs;
		for (UInt32 i = 0; i < kLimbs; ++i) order[count++] = (first + i) % kLimbs;
		for (unsigned i = 0; i < count && taken < wanted; ++i) {
			UInt32 part = order[i];
			if (part == BGSBodyPartData::eBodyPart_Torso && !burst) continue;
			//the engine's dismemberment can run scripts, the body is found again for every limb
			Actor* actor = Victim(hit);
			if (!actor || !actor->GetDead()) return;
			if (!Sever(hit, actor, part, burst)) continue;
			Watch("a dismemberment");
			++taken;
			Log("spike ram: %08X lost part %u at speed %.0f%s", hit.victim.id, part, hit.speed, burst ? ", burst" : "");
		}
		if (!taken) Log("spike ram: %08X had nothing to take at speed %.0f", hit.victim.id, hit.speed);
		Actor* actor = Victim(hit);
		if (!actor || !actor->GetDead()) return;
		NiVector3 at = actor->position;
		PlayRandomFromFolder(taken ? kCrunchFolder : kSplatFolder, 1.0f, &at);
		HungParts::Trophy(hit.vehicle);
	}

	static Watched* Slot(UInt32 victim)
	{
		Watched* slot = nullptr;
		for (Watched& watched : s_watched) {
			if (watched.victim.id == victim) return &watched;
			if (!watched.victim.id && !slot) slot = &watched;
		}
		return slot;
	}

	void Struck(TESObjectREFR* vehicle, Actor* victim)
	{
		float speed = s_cur ? s_cur->planarMotion.speed : 0;
		if (!vehicle || !victim || !std::isfinite(speed) || fabsf(speed) < kMinSpeed || !HungParts::Spiked(vehicle->refID, speed >= 0)) return;
		Actor* attacker = CurrentDriverActor();
		bool playerSide = PlayerSide::Holds(attacker);
		if (victim == attacker || RideImpact::Protected(victim, vehicle->refID, playerSide)) return;
		Watched* slot = Slot(victim->refID);
		if (!slot) return;
		bool known = slot->victim.id && JourneyPair::Resolve(slot->victim) == victim;
		slot->victim = Identity(victim);
		slot->attacker = Identity(attacker);
		slot->playerSide = playerSide;
		slot->vehicle = vehicle->refID;
		slot->end = speed >= 0 ? HungParts::kFront : HungParts::kRear;
		speed = fabsf(speed);
		slot->speed = known && slot->speed > speed ? slot->speed : speed;
		slot->left = kWatchSeconds;
		slot->grind = HungParts::Grinds(vehicle->refID, slot->end == HungParts::kFront);
		if (!known) slot->maimed = false;
		Watch("a ram knockdown");
	}

	//the living bystander a ray from the car first meets, put under watch
	static Watched* Reach(TESObjectREFR* vehicle, const NiVector3& from, const NiVector3& along, float reach, Actor** victim, float* frac)
	{
		UInt32 actorID = 0;
		*frac = 1.0f;
		if (!vehicle
			|| !ProbeRay(from.x, from.y, from.z, from.x + along.x * reach, from.y + along.y * reach, from.z + along.z * reach,
				VehicleFilterInfo(vehicle, 37), frac, &actorID)
			|| !actorID) return nullptr;
		TESForm* form = LookupForm(actorID);
		Actor* found = form && form->IsActor() ? (Actor*)form : nullptr;
		Actor* player = PlayerCharacter::GetSingleton();
		if (!found || !player || (TESObjectREFR*)found == vehicle || found == player || found->IsDeleted() || found->GetDisabled() || found->GetDead() || !found->baseProcess
			|| !found->GetRefNiNode() || RaceActorCollision::Ignores(vehicle->refID, found) || IsRegisteredVehicleActor(found)
			|| RideVehicleForDriver(actorID) || SeatOccupancy::IsSeatedOccupant(actorID) || IsCombatSurrogate(actorID)
			|| RideImpact::Protected(found, vehicle->refID, true)) return nullptr;
		Watched* slot = Slot(actorID);
		//a body already under watch has had its cut
		if (!slot || slot->victim.id) return nullptr;
		*slot = Watched();
		slot->victim = Identity(found);
		if (!slot->victim.id) return nullptr;
		slot->attacker = Identity(player);
		slot->playerSide = true;
		slot->vehicle = vehicle->refID;
		slot->left = kWatchSeconds;
		*victim = found;
		return slot;
	}

	bool Swipe(TESObjectREFR* vehicle, const Config& config, const NiVector3& hub, const NiVector3& outward, float reach, float speed)
	{
		if (!std::isfinite(speed) || speed < kMinSpeed) return false;
		float frac = 1.0f;
		Actor* victim = nullptr;
		Watched* slot = Reach(vehicle, hub, outward, reach, &victim, &frac);
		if (!slot) return false;
		slot->end = HungParts::kSide;
		slot->speed = speed;
		Log("spike ram: hub swipe %08X (%s) at speed %.0f, %.0f out from the hub", slot->victim.id, victim->GetName(), speed, frac * reach);
		//the knockdown can run scripts, nothing of the victim is read after it
		RunOverPush::Strike(victim, vehicle, kSwipeLaunch, outward.x, outward.y, true, config);
		Watch("a hub swipe knockdown");
		return true;
	}

	bool Cut(TESObjectREFR* vehicle, const Config& config, const NiVector3& from, const NiVector3& ahead, float reach, float speed)
	{
		if (!std::isfinite(speed) || speed < kMinSpeed) return false;
		float frac = 1.0f;
		Actor* victim = nullptr;
		Watched* slot = Reach(vehicle, from, ahead, reach, &victim, &frac);
		if (!slot) return false;
		slot->end = HungParts::kFront;
		slot->speed = speed + kBladeSpeed;
		slot->left = kCutSeconds;
		slot->grind = HungParts::Grinds(vehicle->refID, true);
		float launch = speed / 70.0f;
		Log("spike ram: blade cut %08X (%s) at road speed %.0f, worth %.0f", slot->victim.id, victim->GetName(), speed, slot->speed);
		//the knockdown can run scripts, nothing of the victim is read after it
		RunOverPush::Strike(victim, vehicle, launch > kCutLaunch ? launch : kCutLaunch, ahead.x, ahead.y, true, config);
		Watch("a blade knockdown");
		return true;
	}

	void Update(float dt)
	{
		for (Watched& watched : s_watched) {
			if (!watched.victim.id) continue;
			Watched now = watched;
			Actor* victim = Victim(now);
			watched.left -= dt;
			bool dead = victim && victim->GetDead();
			if (!victim || dead || !(watched.left > 0)) watched = Watched();
			else watched.maimed = true;
			if (!victim) continue;
			if (dead || !now.maimed) HungParts::Bloody(now.vehicle, now.end);
			if (dead) {
				if (victim != PlayerCharacter::GetSingleton()) Butcher(now);
			} else if (!now.maimed) Wound(now);
		}
	}

	void Reset()
	{
		for (Watched& watched : s_watched) watched = Watched();
	}
}
