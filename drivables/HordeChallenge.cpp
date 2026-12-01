#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "HordeChallenge.h"
#include "Horde.h"
#include "HordeImpostors.h"
#include "HordeExperience.h"
#include "HordeHudTrace.h"
#include "HordePickups.h"
#include "HordeBoundary.h"
#include "HordeBuggy.h"
#include "RideApi.h"
#include "RaceTravel.h"
#include "Racing.h"
#include "ConfigMenu.h"
#include "SceneApi.h"
#include "Log.h"
#include "EngineUI.h"

namespace Drivables { void CornerMessage(const char* message); }

namespace Drivables::HordeChallenge
{
	constexpr const char* kPlugin = "New Vegas Drivables.esm";
	constexpr UInt32 kWorld = 0x300800, kArrival = 0x300804, kFallbackHome = 0x0CDF05;
	static HordeChallengePolicy::State s_state;
	static Action s_pending = Action::None;
	static unsigned s_kills = 0, s_wave = 1, s_alive = 0;
	static bool s_processing = false, s_updating = false;
	static bool s_started = false, s_results = false, s_offerResults = false, s_newBest = false, s_saved = true;
	static unsigned s_epoch = 0;

	static TESObjectREFR* Arrival()
	{
		TESForm* form = LookupForm(Racing::ResolveForm(kPlugin, kArrival));
		return form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
	}

	bool InArena()
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		//sdk GetParentWorld is unlinked; thiscall(ref) returns the parent cell's world
		TESWorldSpace* world = pc ? ThisCall<TESWorldSpace*>(0x575D70, pc) : nullptr;
		return world && world->refID == Racing::ResolveForm(kPlugin, kWorld);
	}

	bool Active() { return HordeChallengePolicy::Running(s_state.phase); }
	bool Results() { return s_results; }

	Status Current()
	{
		Status status;
		status.phase = s_state.phase;
		status.remaining = HordeChallengePolicy::kDuration - s_state.elapsed;
		status.countdown = s_state.countdown;
		status.kills = s_kills; status.wave = s_wave; status.alive = s_alive;
		status.result = s_state.result; status.records = HordeRecords::Current();
		status.newBest = s_newBest; status.saved = s_saved;
		status.available = Racing::ResolveForm(kPlugin, kWorld) && Arrival() && HordeBuggy::Available();
		status.here = InArena(); status.travelling = RaceTravel::Busy(); status.canReturn = RaceTravel::CanReturn();
		return status;
	}

	void Queue(Action action) { if (action != Action::None) s_pending = action; }

	static void Finish(Phase phase, Result result, bool offer = true)
	{
		unsigned epoch = s_epoch;
		if (s_started) Horde::ChallengeScore(s_kills, s_wave, s_alive);
		s_state.phase = phase; s_state.result = result;
		s_results = s_offerResults = offer && result != Result::Died && InArena();
		if (s_started) {
			s_started = false;
			const auto& records = HordeRecords::Current();
			s_newBest = !records.count || s_kills > records.top[0].kills;
			HordeRecords::Run run = { s_kills, (unsigned)(s_state.elapsed * 1000.0f), s_wave, result };
			s_saved = HordeRecords::Record(run);
		}
		HordeBuggy::Cancel();
		HordePickups::Reset();
		HordeBoundary::Reset();
		Horde::StopChallenge();
		if (epoch != s_epoch) return;
		s_alive = 0;
		const char* label = result == Result::Survived ? "Survived" : result == Result::Wrecked ? "Buggy destroyed"
			: result == Result::Abandoned ? "Left the buggy"
			: result == Result::Died ? "You died" : phase == Phase::Failed ? "Could not start" : "Retired";
		char line[128];
		sprintf_s(line, "Mojave Drive-in Horde: %s. %u kills.", label, s_kills);
		CornerMessage(line);
		Log("horde challenge: %s elapsed %.2f kills %u wave %u", label, s_state.elapsed, s_kills, s_wave);
		HordeExperience::Trace("result");
	}

	bool ProcessPending()
	{
		if (s_processing || s_updating) return false;
		Action action = s_pending;
		s_pending = Action::None;
		if (action == Action::None || Racing::Active() || RaceTravel::Busy()) return false;
		LogScope scope;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || player->GetDead()) return false;
		s_processing = true;
		unsigned epoch = s_epoch;
		bool done = false;
		if (action == Action::Start) {
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (pc && pc->parentCell && !pc->GetDead() && HordeBuggy::Available()) {
				if (TESObjectREFR* arrival = Arrival()) {
					RaceTravel::Arrival trip;
					trip.ref = arrival->refID;
					trip.x = arrival->position.x; trip.y = arrival->position.y; trip.z = arrival->position.z;
					trip.heading = arrival->rotation.z;
					UInt32 world = Racing::ResolveForm(kPlugin, kWorld);
					done = InArena() ? RaceTravel::Reposition(world, trip, kFallbackHome)
						: RaceTravel::Go(world, trip, kFallbackHome, false, RaceTravel::OriginMode::Departure);
				}
			}
			if (epoch != s_epoch) { s_processing = false; return false; }
			if (done) {
				if (s_started) Finish(Phase::Retired, Result::Retired, false);
				if (epoch != s_epoch) { s_processing = false; return false; }
				s_state = {}; s_state.phase = Phase::Travelling;
				s_results = s_offerResults = s_newBest = s_started = false; s_saved = true;
				s_kills = s_alive = 0; s_wave = 1;
				Horde::StopChallenge();
				if (epoch != s_epoch) { s_processing = false; return false; }
				HordeBuggy::Begin();
				CornerMessage("Mojave Drive-in Horde: your apocalyptic buggy is supplied. Get ready...");
				Log("horde challenge: start requested");
			}
			else {
				bool arrival = Arrival() != nullptr, buggy = HordeBuggy::Available();
				Log("horde challenge: start refused player %u cell %u dead %u arrival %08X loaded %u buggy %u",
					pc ? 1u : 0u, pc && pc->parentCell ? 1u : 0u, pc && pc->GetDead() ? 1u : 0u,
					Racing::ResolveForm(kPlugin, kArrival), arrival, buggy);
				CornerMessage(!arrival ? "Horde arrival marker missing. Update New Vegas Drivables.esm."
						: !buggy       ? "Horde's apocalyptic buggy profile is unavailable."
									   : "Horde travel could not start. See new_vegas_drivables.log.");
			}
		}
		else if (action == Action::Retire && Active()) { Finish(Phase::Retired, Result::Retired); done = true; }
		else if (action == Action::Home && RaceTravel::CanReturn()) {
			if (Active()) Finish(Phase::Retired, Result::Retired, false);
			if (epoch == s_epoch) {
				done = RaceTravel::Return();
				if (done) s_results = s_offerResults = false;
				if (done) HordeExperience::Trace("home requested");
			}
		}
		s_processing = false;
		return done;
	}

	static void Step(float dt)
	{
		if (!Active() && !HordeBuggy::OwnsVehicle() && !s_results) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		unsigned epoch = s_epoch;
		bool dead = pc && pc->GetDead();
		bool playing = pc && ui && ui->currentMode == 1 && !ui->pipBoyMode && !ConsoleIsOpen() && !ConfigMenu::IsOpen();
		bool here = InArena(), travelling = RaceTravel::Busy();
		if (s_results && (!here || dead)) s_results = s_offerResults = false;
		if (s_offerResults && ConfigMenu::IsOpen()) s_offerResults = false;
		if (s_offerResults && playing && !travelling) { s_offerResults = false; ConfigMenu::RequestOpen(); }
		HordeBuggy::Update(dt, playing && !dead, here, travelling);
		if (epoch != s_epoch) return;
		if (!Active()) return;
		if (s_state.phase == Phase::Preparing && HordeBuggy::Failed()) { Finish(Phase::Failed, Result::Unavailable); return; }
		if (s_state.phase == Phase::Running) Horde::ChallengeScore(s_kills, s_wave, s_alive);
		Phase before = s_state.phase;
		bool prepared = true;
		if (playing && here && !travelling && !dead && std::isfinite(dt) && dt > 0
			&& (before == Phase::Preparing || before == Phase::Countdown)) {
			prepared = HordeImpostors::Prepare();
			if (epoch != s_epoch) return;
		}
		float advance = before == Phase::Countdown && !prepared && dt >= s_state.countdown ? 0 : dt;
		HordeChallengePolicy::Advance(s_state, advance, playing, here, travelling, dead, HordeBuggy::Ready(), HordeBuggy::Destroyed());
		if (before == s_state.phase) {
			if (s_state.phase==Phase::Running) {
				HordeBoundary::Update(playing && here && !travelling);
				if (epoch!=s_epoch) return;
				HordePickups::Update(dt,playing && here && !travelling);
			}
			return;
		}
		if (s_state.phase == Phase::Running) {
			unsigned epoch = s_epoch;
			bool started = Horde::StartChallenge();
			if (epoch != s_epoch) return;
			if (!started) { Finish(Phase::Failed, Result::Unavailable); return; }
			s_started = true;
			HordePickups::Begin(GetPlayerVehicle());
			HordeBoundary::Begin(GetPlayerVehicle());
			CornerMessage("The horde is coming. Survive!");
			Log("horde challenge: running");
		}
		else if (!Active()) Finish(s_state.phase, s_state.result);
	}

	void Update(float dt)
	{
		if (s_updating || s_processing) return;
		s_updating = true;
		Step(dt);
		s_updating = false;
		HordeHudTrace::Sample hud;
		if (HordeHudTrace::Poll(dt, Active(), hud))
			Log("horde hud: phase %u elapsed %.2f kills %u present %u draw %u submitted %u gates %02X stage %u viewport %ux%u meshes %u empty %u vertices boundary/pickups/counter %u/%u/%u alpha %u",
				(unsigned)s_state.phase, s_state.elapsed, s_kills, hud.queued, hud.drawn, hud.submitted,
				hud.gates, (unsigned)hud.stage, hud.width, hud.height, hud.meshes, hud.emptyCounters,
				hud.boundaryVertices, hud.pickupVertices, hud.counterVertices, hud.counterAlpha);
	}

	void Reset()
	{
		HordeExperience::Trace("reset");
		++s_epoch;
		HordeBuggy::Reset();
		HordePickups::Reset();
		HordeBoundary::Reset();
		s_pending = Action::None; s_state = {};
		s_started = s_results = s_offerResults = s_newBest = false; s_saved = true;
		s_kills = s_alive = 0; s_wave = 1;
	}
}
