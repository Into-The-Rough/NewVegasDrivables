#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "EngineDemand.h"
#include "EngineDemandAccess.h"
#include "Config.h"
#include "DashboardAccess.h"
#include "Plane.h"
#include "audio/BankLoopRuntime.h"
#include "audio/SoundPlayback.h"
#include "audio/VehicleAudioFrame.h"
#include "audio/FnvAudioBackend.h"
#include "audio/StartupTrace.h"
#include "audio/LoopApi.h"
#include "dynamics/KickstartPolicy.h"
#include "Log.h"
#include "src/NpcEngineAudio.h"
#include <cmath>
#include <cstdlib>

namespace Drivables::EngineDemand
{
	static bool s_previousKey = false;
	static float s_previousThrottle = 0;

	void ResetPlayerThrottle() { s_previousThrottle = 0; }

	void PlayLifecycleSound(const Config& config, const SoundPlayback::Source& source, const char* path)
	{
		//the rotor owns its audible start/stop, the lifecycle cues contain a whole flyby
		if (UsesRotorcraftPresentation(config)) return;
		if (SessionAudio::VertibirdAudio(config)) SoundPlayback::PlayAttachedVehicleSound(source, path, 1.0f, false);
		else SoundPlayback::PlayAttachedVehicleSound(source, path, 1.0f);
	}

	static void StartRunning(State& state, const Config& config, const Outputs& output,
		const SoundPlayback::Source& source, bool profileAudio)
	{
		if (!source.ai) StartupTrace::Mark("physical engine running");
		state.running = true;
		state.kicks = 0;
		state.kickSample = false;
		//rotor layers start at the configured idle instead of the car fallback's 3400 rpm
		output.rpm = (profileAudio || SessionAudio::VertibirdAudio(config)) && config.engineIdleRPM > 0
			? config.engineIdleRPM : 3400.0f;
		output.engineOmega = DrivingDynamics::RPMToOmega(output.rpm);
	}

	bool ProfileAudio(const SoundPlayback::Source& source) { return !source.ai && VehicleAudio::Selected(); }

	void Start(State& state, SessionAudio::State& audio, const Config& config,
		const Outputs& output, const SoundPlayback::Source& source, UInt8 surface)
	{
		if (state.running) return;
		bool profileAudio = ProfileAudio(source);
		if (audio.frame.dismountAudioStarted) {
			//ignition still completes physically, but cannot restart audio during exit
			StartRunning(state, config, output, source, profileAudio);
			return;
		}
		SessionAudio::StartBeds(audio, config, profileAudio, source.vehicleID, surface);
		StartRunning(state, config, output, source, profileAudio);
		SessionAudio::SeedMix(audio, config, profileAudio, output.rpm);
		VehicleAudioFrame::BeginLoops(audio.frame);
		if (profileAudio) {
			if (VehicleAudio::Cranking()) VehicleAudio::NotifyEngineRunning();
			else VehicleAudio::Begin(config.profileExhaust != 0);
		}
		Log("sim: engine loops started (%s, entry %.0f rpm)",
			profileAudio ? "profile" : (SessionAudio::VertibirdAudio(config) ? "vertibird" : "legacy"), output.rpm);
	}

	void Cut(State& state, SessionAudio::State& audio, const Config& config,
		const Outputs& output, const SoundPlayback::Source& source, const char* reason)
	{
		NpcEngineAudio::Stop(audio.npcEngine);
		bool profileShutdown = !source.ai && ProfileAudio(source)
			&& VehicleAudio::SelectedHasShutdownSample();
		if (!source.ai && !audio.frame.dismountAudioStarted) {
			if (profileShutdown) VehicleAudio::RequestStop();
			else VehicleAudio::NotifyCut();
		}
		Sound* eng[3] = { &audio.sndIdle, &audio.sndLow, &audio.sndHigh };
		for (int i = 0; i < 3; i++) {
			if (eng[i]->soundKey != 0xFFFFFFFF) {
				//thiscall with no args; queues audio command 4
				((bool(__thiscall*)(Sound*))kAddr_SoundStop)(eng[i]);
				*eng[i] = Sound();
			}
		}
		state.running = false;
		state.startTimer = 0;
		state.kicks = 0;
		state.kickSample = false;
		output.boostActive = false;
		audio.volHoverStrain = audio.volHoverBrake = -100.0f;
		SoundPlayback::SetLoopVolDb(source, audio.sndHoverStrain, -100.0f);
		SoundPlayback::SetLoopVolDb(source, audio.sndBrake, -100.0f);
		if (!profileShutdown && !audio.frame.dismountAudioStarted)
			PlayLifecycleSound(config, source, config.sndDisengage);
		Log("sim: engine cut (%s)", reason);
	}

	static void StartSample(SessionAudio::State& audio, const Config& config, const SoundPlayback::Source& source,
		bool profileStart, bool overrideStart)
	{
		//the replacement remains an unmanaged one-shot so its full engine-catch tail survives
		if (!audio.frame.dismountAudioStarted && (profileStart || overrideStart))
			VehicleAudio::Begin(config.profileExhaust != 0, true, !overrideStart);
		if (!audio.frame.dismountAudioStarted && (!profileStart || overrideStart))
			PlayLifecycleSound(config, source, config.sndIgnition);
	}

	enum class Refusal {
		None,
		Engines,
		Fuel
	};

	static Refusal StartRefusal(const Config& config, UInt32 vehicle)
	{
		if (config.fixedWing && Plane::EnginesFailed(vehicle)) return Refusal::Engines;
		if (config.fuelOn && DashboardAccess::Fuel(vehicle, config) <= 0) return Refusal::Fuel;
		return Refusal::None;
	}

	bool CanStart(const Config& config, UInt32 vehicle) { return StartRefusal(config, vehicle) == Refusal::None; }

	bool CanRun(const State& state, const Config& config, UInt32 vehicle)
	{
		return state.running || (IsMotorized(config) && CanStart(config, vehicle));
	}

	void Ignite(State& state, SessionAudio::State& audio, const Config& config,
		const SoundPlayback::Source& source, unsigned kicks)
	{
		if (state.running || state.startTimer > 0) return;
		Refusal refusal = StartRefusal(config, source.vehicleID);
		if (refusal == Refusal::Engines) {
			unsigned engines = Plane::EngineCount(source.vehicleID);
			CornerMessage(engines == 1 ? "The engine needs repairs." : engines == 2 ? "Both engines need repairs."
				: "All engines need repairs.");
			return;
		}
		if (refusal == Refusal::Fuel) {
			if (!source.ai)
				CornerMessage(config.reactorCoolant ? "Reactor needs coolant before restarting."
						: config.fuelCells          ? "The cells are depleted."
						: config.flamerFuel         ? "The burner tanks are empty."
													: "The tank is dry.");
			return;
		}
		bool profileAudio = ProfileAudio(source);
		bool profileStart = profileAudio && VehicleAudio::SelectedHasStartSample();
		bool overrideStart = profileAudio && config.ignitionOverridesProfile
			&& !SoundDisabled(config.sndIgnition);
		if (!source.ai) {
			if (!StartupTrace::Active()) StartupTrace::Begin(source.vehicleID, false);
			StartupTrace::Mark(overrideStart ? "ignition override one-shot" : profileStart
				? "ignition profile startup" : "ignition legacy/disabled");
		}
		if (kicks) {
			//the catch sample waits for the bottom of the last stroke, the loops follow it as usual
			state.kicks = kicks;
			state.kickClock = 0;
			state.kickSample = true;
			state.startTimer = KickstartPolicy::CatchTime(kicks) + KickstartPolicy::kCatchLead;
			if (!source.ai) StartupTrace::Mark("kickstart sequence armed");
			return;
		}
		StartSample(audio, config, source, profileStart, overrideStart);
		state.startTimer = 1.05f;
	}

	void Crank(State& state, SessionAudio::State& audio, const Config& config,
		const SoundPlayback::Source& source, float dt)
	{
		if (!state.kicks || state.running) return;
		if (std::isfinite(dt) && dt > 0) state.kickClock += dt;
		if (state.kickSample && state.kickClock >= KickstartPolicy::CatchTime(state.kicks)) {
			state.kickSample = false;
			bool profileAudio = ProfileAudio(source);
			bool profileStart = profileAudio && VehicleAudio::SelectedHasStartSample();
			bool overrideStart = profileAudio && config.ignitionOverridesProfile && !SoundDisabled(config.sndIgnition);
			StartSample(audio, config, source, profileStart, overrideStart);
			if (!source.ai) StartupTrace::Mark("kickstart catch");
		}
	}

	void ApplyDamage(State& state, TESObjectREFR* vehicle, const Config& config,
		float dt, float& throttle, const SessionAudio::State& audio, const SoundPlayback::Source& source)
	{
		if (config.damageFx && IsMotorized(config) && !IsVtolAircraft(config)) {
			state.healthPoll -= dt;
			if (state.healthPoll <= 0) {
				state.healthPoll = 0.25f;
				float baseHp = VehicleBaseHealth(vehicle);
				float curHp = VehicleCurrentHealth(vehicle);
				state.healthFraction = baseHp > 0 ? curHp / baseHp : 1.0f;
			}
			if (state.healthFraction < 0.35f && !config.fixedWing) {
				float cap = state.healthFraction < 0.15f ? 0.45f : 0.65f;
				if (throttle > cap) throttle = cap;
				state.misfireTimer -= dt;
				if (state.misfireTimer <= 0) {
					state.misfireTimer = (state.healthFraction < 0.15f ? 3.3f : 6.6f)
						* (0.7f + (rand() % 100) * 0.006f);
					state.misfireCut = 0.13f;
					if (!audio.frame.dismountAudioStarted)
						SoundPlayback::PlayAttachedVehicleSound(source, "Data\\Sound\\fx\\drivables\\backfire.wav", 0.55f);
				}
			}
			if (state.misfireCut > 0) { state.misfireCut -= dt; throttle = 0; }
		}
	}

	void UpdateIgnition(State& state, SessionAudio::State& audio, const Config& config,
		const Outputs& output, const SoundPlayback::Source& source, float& throttle, bool (*held)(RideControls::Action), unsigned kicks)
	{
		bool ignKey = !source.ai && IsMotorized(config) && held(RideControls::Action::Ignition);
		float ignitionIntent = config.fixedWing ? (held(RideControls::Action::MoveForward) ? 1.0f : 0) : throttle;
		bool throttleIgnitionEdge = source.ai ? throttle != 0
			: fabsf(ignitionIntent) > 0.001f && fabsf(s_previousThrottle) <= 0.001f;
		bool ignitionStopped = false;
		if (ignKey && !s_previousKey) {
			if (state.running) {
				Cut(state, audio, config, output, source, "ignition");
				ignitionStopped = true;
			} else Ignite(state, audio, config, source, kicks);
		}
		if (!source.ai) {
			s_previousKey = ignKey;
			s_previousThrottle = ignitionIntent;
		}
		if (IsMotorized(config) && throttleIgnitionEdge && !ignitionStopped
			&& !state.running && state.startTimer <= 0)
			Ignite(state, audio, config, source, kicks); //auto-start on throttle
		if (!state.running) throttle = 0;
	}
}
