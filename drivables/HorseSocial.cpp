#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "HorseSocial.h"
#include "HorseSocialPolicy.h"
#include "HorsePersonality.h"
#include "HorseJourney.h"
#include "HorseCareAccess.h"
#include "HorseOwnership.h"
#include "HorseAppearance.h"
#include "HorseMount.h"
#include "HorseCrap.h"
#include "HorseReactions.h"
#include "HorseReactionAnimation.h"
#include "HorseReactionClips.h"
#include "HorseVoice.h"
#include "Config.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "Log.h"
#include <cmath>

namespace Drivables { extern Config s_cfgGlobal; bool HorsePettingActive(UInt32 refID); }

namespace Drivables::HorseSocial
{
	using namespace HorseReactionAnimation;
	struct Snapshot {
		unsigned id = 0;
		HorseSocialPolicy::Sample policy;
		HorseAffinity::View affinity;
		std::uintptr_t horse = 0, horseRoot = 0, player = 0, playerRoot = 0;
		std::uintptr_t horseCell = 0, playerCell = 0, horseWorld = 0, playerWorld = 0;
		unsigned horseCellID = 0, playerCellID = 0;
		bool horseInterior = false, playerInterior = false;
		float hx = 0, hy = 0, hz = 0, yaw = 0, px = 0, py = 0, pz = 0;
		HorsePersonality::Kind personality = HorsePersonality::Kind::Steady;
		bool safe = false, still = false, front = false, beside = false, visible = false, right = false;
	};
	struct Active {
		unsigned id = 0;
		Clip clip = Count;
		Snapshot scene;
		bool greeting = false, sounded = false, afterRide = false;
		float elapsed = 0;
	};
	static HorseSocialPolicy::State s_arrival;
	static Active s_active;
	static Snapshot s_journeyScene;
	static unsigned s_horse = 0, s_epoch = 0;
	static float s_poll = 0;
	static bool s_busy = false;
	struct Guard { Guard() { s_busy = true; } ~Guard() { s_busy = false; } };

	static Actor* Resolve(unsigned id)
	{
		unsigned epoch = s_epoch;
		auto* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->IsActor() || epoch != s_epoch || LookupForm(id) != form) return nullptr;
		auto* actor = static_cast<Actor*>(form);
		bool disabled = actor->GetDisabled();
		if (epoch != s_epoch || LookupForm(id) != form) return nullptr;
		return !disabled && !actor->IsDeleted() && !actor->GetDead()
			&& actor->baseForm && HorseAppearance::IsBase(actor->baseForm->refID) ? actor : nullptr;
	}
	static bool Unchanged(const Snapshot& scene, unsigned epoch)
	{
		if (epoch != s_epoch) return false;
		auto* form = LookupForm(scene.id);
		auto* player = PlayerCharacter::GetSingleton();
		if (!form || reinterpret_cast<std::uintptr_t>(form) != scene.horse
			|| !player || reinterpret_cast<std::uintptr_t>(player) != scene.player) return false;
		auto* horse = static_cast<Actor*>(form);
		auto* hc = horse->parentCell;
		auto* pc = player->parentCell;
		return hc && pc && reinterpret_cast<std::uintptr_t>(hc) == scene.horseCell
			&& reinterpret_cast<std::uintptr_t>(pc) == scene.playerCell
			&& hc->refID == scene.horseCellID && pc->refID == scene.playerCellID
			&& reinterpret_cast<std::uintptr_t>(hc->worldSpace) == scene.horseWorld
			&& reinterpret_cast<std::uintptr_t>(pc->worldSpace) == scene.playerWorld
			&& hc->IsInterior() == scene.horseInterior && pc->IsInterior() == scene.playerInterior
			&& reinterpret_cast<std::uintptr_t>(horse->GetRefNiNode()) == scene.horseRoot
			&& reinterpret_cast<std::uintptr_t>(player->GetRefNiNode()) == scene.playerRoot
			&& horse->position.x == scene.hx && horse->position.y == scene.hy && horse->position.z == scene.hz
			&& horse->rotation.z == scene.yaw && player->position.x == scene.px
			&& player->position.y == scene.py && player->position.z == scene.pz && epoch == s_epoch;
	}
	static Snapshot Read(unsigned id, bool sight)
	{
		Snapshot result;
		unsigned epoch = s_epoch;
		result.id = id;
		result.policy.attention = s_cfgGlobal.horseSocialInteractions;
		result.policy.greetings = s_cfgGlobal.horseSocialInteractions && s_cfgGlobal.horseGreetings;
		result.affinity = HorseAffinity::Get(id);
		result.personality = HorsePersonality::FromTraits(HorseOwnership::Experience(id));
		result.policy.attentionSettle = HorsePersonality::AttentionSettle(result.personality);
		result.policy.bond = result.affinity.bond * .0001f;
		auto* horse = Resolve(id);
		auto* player = PlayerCharacter::GetSingleton();
		if (!horse || !player || !player->parentCell || !horse->parentCell || player->GetDead()) return result;
		if (epoch != s_epoch) return {};
		bool sameSpace = horse->parentCell == player->parentCell
			|| (!horse->parentCell->IsInterior() && !player->parentCell->IsInterior()
				&& horse->parentCell->worldSpace && horse->parentCell->worldSpace == player->parentCell->worldSpace);
		auto* root = horse->GetRefNiNode();
		auto* playerRoot = player->GetRefNiNode();
		if (!sameSpace || !root || !playerRoot) return result;
		float x = player->position.x - horse->position.x, y = player->position.y - horse->position.y;
		float z = player->position.z - horse->position.z;
		float distance = std::sqrt(x*x + y*y + z*z);
		if (!std::isfinite(distance) || !std::isfinite(horse->rotation.z)) return result;
		result.policy.distance = distance;
		result.horse = reinterpret_cast<std::uintptr_t>(horse);
		result.horseRoot = reinterpret_cast<std::uintptr_t>(root);
		result.player = reinterpret_cast<std::uintptr_t>(player);
		result.playerRoot = reinterpret_cast<std::uintptr_t>(playerRoot);
		result.horseCell = reinterpret_cast<std::uintptr_t>(horse->parentCell);
		result.playerCell = reinterpret_cast<std::uintptr_t>(player->parentCell);
		result.horseWorld = reinterpret_cast<std::uintptr_t>(horse->parentCell->worldSpace);
		result.playerWorld = reinterpret_cast<std::uintptr_t>(player->parentCell->worldSpace);
		result.horseCellID = horse->parentCell->refID; result.playerCellID = player->parentCell->refID;
		result.horseInterior = horse->parentCell->IsInterior(); result.playerInterior = player->parentCell->IsInterior();
		result.hx = horse->position.x; result.hy = horse->position.y; result.hz = horse->position.z;
		result.yaw = horse->rotation.z;
		result.px = player->position.x; result.py = player->position.y; result.pz = player->position.z;
		float forward = x * std::sin(horse->rotation.z) + y * std::cos(horse->rotation.z);
		result.front = forward >= 0 && std::fabs(z) <= 100;
		result.beside = forward >= -100 && std::fabs(z) <= 100;
		result.right = x * std::cos(horse->rotation.z) - y * std::sin(horse->rotation.z) >= 0;
		auto ride = HorseMount::ReactionState(id);
		if (!Unchanged(result, epoch)) return {};
		result.policy.riding = GetPlayerVehicle() == id || VehicleBusy(id);
		result.still = ride.still;
		bool owned = HorseOwnership::IsOwned(horse);
		if (!Unchanged(result, epoch)) return {};
		bool combat = horse->IsInCombat(false);
		if (!Unchanged(result, epoch)) return {};
		bool knocked = player->GetHasKnockedState();
		if (!Unchanged(result, epoch)) return {};
		bool sitting = player->GetSitSleepState();
		if (!Unchanged(result, epoch)) return {};
		bool idle = HorseMount::CanCrap(horse);
		if (!Unchanged(result, epoch)) return {};
		result.safe = result.affinity.known && !result.affinity.wary && !result.policy.riding
			&& !ride.rider && ride.safe && owned && !player->pcInCombat && !combat && !knocked && !sitting
			&& !HorsePettingActive(id) && !HorseCrap::Busy(id) && !HorseReactions::Busy(id)
			&& HorseReactions::SocialReady(id) && idle;
		result.policy.eligible = result.safe && result.still && result.front
			&& distance <= 320 && !result.affinity.socialRemaining;
		if (sight && result.safe && result.still && distance <= 320
			&& (result.front || ((HorseJourney::Pending(id) || s_active.afterRide) && result.beside))) {
			//sdk getlos is cached; thiscall force-ray,target,highpoint,out,skip-fov, ret 14h, bool in al.
			bool visible = ThisCall<bool>(0x88B880, horse, true, player, false, nullptr, true);
			result.visible = visible;
			if (!visible || !Unchanged(result, epoch)) {
				result.safe = false;
				result.front = false;
				result.policy.eligible = false;
			}
		}
		return result;
	}
	static bool SameScene(const Snapshot& a, const Snapshot& b)
	{
		return a.horse && a.horse == b.horse && a.horseRoot == b.horseRoot
			&& a.player == b.player && a.playerRoot == b.playerRoot
			&& a.horseCell == b.horseCell && a.playerCell == b.playerCell
			&& a.horseCellID == b.horseCellID && a.playerCellID == b.playerCellID
			&& a.horseWorld == b.horseWorld && a.playerWorld == b.playerWorld
			&& a.horseInterior == b.horseInterior && a.playerInterior == b.playerInterior;
	}
	static void Cancel(float ease)
	{
		auto previous = s_active;
		s_active = {};
		if (previous.id) StopClip(previous.id, previous.clip, ease);
	}
	static void StartCue(unsigned id, Clip clip, const Snapshot& scene, bool greeting, bool afterRide = false)
	{
		if (HorseOwnership::ActiveHorseRefID() != id) return;
		unsigned epoch = s_epoch;
		s_active = { id, clip, scene, greeting };
		s_active.afterRide = afterRide;
		bool started = Start(id, clip);
		if (epoch != s_epoch) { StopClip(id, clip, 0); return; }
		if (!started) { s_active = {}; return; }
		auto now = Read(id, false);
		if (epoch != s_epoch) return;
		if (!now.safe || !SameScene(scene, now) || HorseOwnership::ActiveHorseRefID() != id
			|| (clip != WhistleEars && (!now.still || now.policy.distance > 320
				|| !(afterRide ? now.beside : now.front)))) Cancel(0);
	}
	void Reset()
	{
		++s_epoch;
		HorseJourney::Reset();
		s_journeyScene = {};
		s_horse = 0;
		s_poll = 0;
		s_arrival = {};
		Cancel(0);
	}
	bool Busy(unsigned id) { return id && s_active.id == id; }
	void Whistle(unsigned id)
	{
		if (s_busy || !id) return;
		Guard guard;
		unsigned epoch = s_epoch;
		if (s_horse != id) { s_horse = id; s_arrival = {}; }
		HorseSocialPolicy::SuppressArrival(s_arrival);
		HorseJourney::Reset();
		s_arrival.called = true;
		Cancel(.2f);
		if (epoch != s_epoch) return;
		bool answered = HorseVoice::Play(id,
			"Data\\Sound\\fx\\drivables\\hap_horse\\reactions\\nicker.wav", .8f, HorseVoice::Friendly, 3);
		if (epoch != s_epoch) return;
		Log("horse social: %08X whistle answer %s", id, answered ? "played" : "voice busy or unavailable");
		auto scene = Read(id, false);
		if (epoch == s_epoch && scene.safe) StartCue(id, WhistleEars, scene, false);
	}
	void Update(float dt, bool gameplay)
	{
		if (!gameplay || !std::isfinite(dt) || dt <= 0 || dt > 1) { HorseJourney::Pause(); return; }
		if (s_busy || !gameplay || !std::isfinite(dt) || dt <= 0) return;
		Guard guard;
		unsigned epoch = s_epoch;
		unsigned id = HorseOwnership::ActiveHorseRefID();
		if (id != s_horse) {
			if (s_horse) HorseJourney::Reset();
			s_journeyScene = {};
			s_horse = id;
			s_arrival = {};
			Cancel(.2f);
			if (epoch != s_epoch) return;
		}
		if (!id) return;
		s_poll += std::fmin(dt, .1f);
		bool poll = s_poll >= .25f;
		if (!poll && !s_active.id) return;
		bool sight = poll && (s_arrival.armed || s_arrival.approaching || s_arrival.greeting.returning
			|| HorseJourney::Pending(id)
			|| (s_active.id && s_active.clip != WhistleEars));
		auto scene = Read(id, sight);
		if (epoch != s_epoch) return;
		if (HorseOwnership::ActiveHorseRefID() != id || (scene.horse && !Unchanged(scene, epoch))) {
			HorseJourney::Reset(); s_arrival = {}; s_journeyScene = {};
			Cancel(0);
			return;
		}
		if (s_active.id) {
			bool ears = s_active.clip == WhistleEars;
			bool safe = scene.safe && SameScene(s_active.scene, scene)
				&& (ears || (s_cfgGlobal.horseSocialInteractions && (!s_active.greeting || s_cfgGlobal.horseGreetings)
					&& scene.still && (scene.front || (s_active.afterRide && scene.beside))
					&& scene.policy.distance <= 500));
			s_active.elapsed += std::fmin(dt, .1f);
			if (!safe) {
				Log("horse social: %08X cancelled by activity or scene change", id);
				Cancel(.2f);
			} else if (s_active.elapsed > 5) Cancel(.2f);
			else if (!Playing(id, s_active.clip)) s_active = {};
			else if (s_active.greeting && !s_active.sounded
				&& Progress(id, Head) >= HorseReactionClips::Get(s_active.clip)->cue) {
				s_active.sounded = true;
				HorseVoice::Play(id, "Data\\Sound\\fx\\drivables\\hap_horse\\reactions\\nicker.wav",
					.8f, HorseVoice::Greeting, 3);
			}
			if (epoch != s_epoch) return;
		}
		if (!poll) return;
		float elapsed = s_poll;
		s_poll = 0;
		bool mounted = GetPlayerVehicle() == id;
		bool same = SameScene(s_journeyScene, scene);
		bool playerStill = same && std::hypot(std::hypot(scene.px - s_journeyScene.px,
			scene.py - s_journeyScene.py), scene.pz - s_journeyScene.pz) <= 2;
		if (!mounted && s_journeyScene.horse && !same) HorseJourney::Reset();
		s_journeyScene = scene;
		bool dismounted = !HorseCareDriving() && !HorseCareMounting()
			&& !HorseMount::Active() && !HorseMount::DismountClipActive() && scene.horse;
		HorseJourney::Arrival arrival { id, mounted, dismounted, scene.safe,
			scene.policy.distance >= 0 && scene.policy.distance <= 320,
			scene.still && playerStill && scene.beside && scene.visible, s_cfgGlobal.horseSocialInteractions && !s_active.id
				&& scene.affinity.stage >= HorseAffinityPolicy::Familiar && !scene.affinity.socialRemaining };
		if (HorseJourney::Observe(arrival, static_cast<HorseJourney::Clock>(elapsed * HorseAffinityPolicy::kSecond + .5))) {
			HorseSocialPolicy::SuppressArrival(s_arrival);
			if (HorseOwnership::ReserveSocial(id, 30 * HorseAffinityPolicy::kSecond)) {
				Log("horse social: %08X after-ride acknowledgement", id);
				StartCue(id, scene.right ? ReturnRight : ReturnLeft, scene, false, true);
			}
			return;
		}
		scene.policy.eligible = scene.policy.eligible && !s_active.id;
		auto cue = HorseSocialPolicy::Step(s_arrival, elapsed, scene.policy);
		if (cue == HorseSocialPolicy::Cue::None) return;
		bool greeting = cue == HorseSocialPolicy::Cue::Return;
		if (!HorseOwnership::ReserveSocial(id, (greeting ? 180 : 30) * HorseAffinityPolicy::kSecond)) return;
		bool sustained = greeting || scene.affinity.stage >= (scene.personality == HorsePersonality::Kind::Reserved
			? HorseAffinityPolicy::Trusted : HorseAffinityPolicy::Familiar);
		Clip clip = sustained ? (scene.right ? ReturnRight : ReturnLeft) : (scene.right ? AttendRight : AttendLeft);
		Log("horse social: %08X %s %s, affinity %u", id,
			greeting ? "return" : "attention", scene.right ? "right" : "left", scene.affinity.bond);
		StartCue(id, clip, scene, greeting);
	}
}
