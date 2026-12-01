#include "nvse/GameAPI.h"
#include "VehicleAudioFrame.h"
#include "BankLoopRuntime.h"
#include "SoundPlayback.h"
#include "PostLoadFade.h"
#include "StartupTrace.h"
#include "FnvAudioBackend.h"
#include "drivables/Config.h"
#include "drivables/DashboardAccess.h"
#include "drivables/Log.h"
#include "src/NpcEngineAudio.h"
#include <cmath>

namespace Drivables::VehicleAudioFrame
{
	static float s_audioDbgTimer = 0;
	static unsigned s_prevAudioSubmits = 0, s_prevAudioAcquires = 0;
	static int s_prevAudioSwaps = 0;

	static float AudioDelta(unsigned current, unsigned previous)
	{
		return (float)(current >= previous ? current - previous : current);
	}

	static bool ProfileAudio(const SoundPlayback::Source& source)
	{
		return !source.ai && VehicleAudio::Selected();
	}

	Start Prepare(bool ai, VehicleAudio::PostLoadFade& fade, float& engineStartTimer, float dt)
	{
		if (!ai && fade.gain < 1.0f) {
			if (!fade.clockStarted && fade.elapsed == 0)
				StartupTrace::Mark("post-load loop fade begins on audio update");
			fade.Update(GetTickCount());
			if (fade.gain == 1.0f)
				StartupTrace::Mark("post-load loop fade complete");
		}
		if (engineStartTimer > 0) {
			engineStartTimer -= dt;
			return engineStartTimer <= 0 ? Start::StartLoops : Start::Wait;
		}
		return Start::Continue;
	}

	void ObserveShift(State& state, float shiftTimer, SInt32 direction)
	{
		//the timer edge starts the envelope; shiftchanged latches torque handover
		bool directionChanged = direction != state.prevDirection;
		if (directionChanged || (state.prevShiftTimer <= 0 && shiftTimer > 0)) {
			state.shiftStartPending = true;
			state.shiftReversalPending = directionChanged;
		}
		state.prevShiftTimer = shiftTimer;
		state.prevDirection = direction;
	}

	void BeginLoops(State& state)
	{
		state.prevShiftTimer = 0;
		state.shiftStartPending = state.shiftReversalPending = false;
		s_prevAudioSubmits = 0;
		s_prevAudioAcquires = 0;
		s_prevAudioSwaps = 0;
	}

	void Present(SessionAudio::State& state, const Config& config, const SessionAudio::MixInput& input,
		const LiveSignals& live, const SoundPlayback::Source& source, float dt)
	{
		auto mix = SessionAudio::UpdateMix(state, config, input, dt);
		bool npcAudio = source.ai && source.driving && !source.passive && input.engineOn
			&& config.profileAudio && config.audioProfile[0] && IsMotorized(config)
			&& !UsesRotorcraftPresentation(config) && !state.frame.dismountAudioStarted;
		if (!npcAudio) NpcEngineAudio::Stop(state.npcEngine);

		//the top-level inactive tick owns the shutdown clock, never advance it twice
		if ((ProfileAudio(source) || npcAudio) && !state.frame.dismountAudioStarted) {
			VehicleAudio::SessionInput audio;
			audio.dt = dt;
			audio.rpm = live.rpm;
			audio.throttle = input.throttle;
			audio.torqueNorm = live.torqueNorm;
			audio.clutch = live.clutch;
			audio.shiftActive = live.dynamics.shiftTimer > 0;
			audio.shiftProgress = live.dynamics.shiftDuration > 0
				? 1.0f - live.dynamics.shiftTimer / live.dynamics.shiftDuration : 1.0f;
			if (audio.shiftProgress < 0) audio.shiftProgress = 0;
			else if (audio.shiftProgress > 1.0f) audio.shiftProgress = 1.0f;
			audio.shiftTargetRPM = live.dynamics.shiftTargetRPM;
			audio.shiftTargetValid = audio.shiftActive && std::isfinite(audio.shiftTargetRPM)
				&& audio.shiftTargetRPM > 0;
			audio.shiftTorqueScale = live.dynamics.shiftTorqueScale;
			audio.handoverLatch = live.dynamics.shiftChanged;
			audio.gear = (int)live.dynamics.gear;
			audio.sourceGear = (int)live.dynamics.shiftFromGear;
			audio.pendingGear = (int)live.dynamics.pendingGear;
			audio.shiftReason = live.dynamics.shiftReason;
			audio.shiftDuration = live.dynamics.shiftDuration;
			audio.shiftStarted = state.frame.shiftStartPending;
			audio.shiftIsReversal = state.frame.shiftReversalPending;
			state.frame.shiftStartPending = state.frame.shiftReversalPending = false;
			VehicleAudio::ShiftKind legacyShift = VehicleAudio::kShift_None;
			if (npcAudio) NpcEngineAudio::Update(state.npcEngine, source.vehicleID, config.audioProfile,
				config.profileExhaust != 0, audio);
			else VehicleAudio::Update(audio, &legacyShift);
			if (!npcAudio && VehicleAudio::Degraded()) {
				Log("audio: profile audio failed, reverting this vehicle to legacy audio");
				VehicleAudio::HardStop();
				VehicleAudio::ClearSelection();
				SessionAudio::StartFallbackEngineLoops(state, config);
			}
			if (legacyShift == VehicleAudio::kShift_Up)
				SoundPlayback::PlayAttachedVehicleSound(source, config.sndClutch, kClutchVolume);
		}

		if (state.frame.suspLoud > 0) state.frame.suspLoud -= dt;
		s_audioDbgTimer -= dt;
		state.frame.audioDbgElapsed += dt;
		if (s_audioDbgTimer <= 0) {
			float window = state.frame.audioDbgElapsed > 0.01f ? state.frame.audioDbgElapsed : 2.0f;
			s_audioDbgTimer = 2.0f;
			state.frame.audioDbgElapsed = 0;
			Log("sim: audio rpm %.0f thr %.2f g%u idle %.1f low %.1f high %.1f road %.1f wind %.1f sq %.1f dirt %.1f drift %.0f mps %.1f boost %.0f fuel %.1f tyre cuts %u",
				live.rpm, input.throttle, live.gear, state.volIdle, state.volLow, state.volHigh, mix.roadDb, mix.windDb, state.volSkid, state.volDirt, mix.driftPower, mix.metresPerSecond, live.boostCharge,
				config.fuelOn ? DashboardAccess::Fuel(source.vehicleID, config) : -1.0f, SessionAudio::TyreAudibleCuts());
			if (ProfileAudio(source)) {
				//a session begin resets the backend counters, so a delta can run backwards
				unsigned submits = VehicleAudio::Submissions();
				float lowSpeed = 0, highSpeed = 0;
				VehicleAudio::SpeedRange(lowSpeed, highSpeed);
				unsigned acquires = VehicleAudio::Acquisitions();
				Log("sim: profile audio physical %.0f audible %.0f load %.2f/%.2f/%.2f torque-scale %.2f clutch %.2f shift %.2f phase %.3f mode glide cents/s %.0f voices %d peak %d intervals %d submits %u/s failures %u cuts %u starts %u drains %u",
					VehicleAudio::PhysicalRPM(), VehicleAudio::SmoothedRPM(),
					VehicleAudio::RawLoad(), VehicleAudio::FilteredLoad(),
					VehicleAudio::SmoothedLoad(), live.dynamics.shiftTorqueScale, live.dynamics.clutch,
					VehicleAudio::ShiftGain(), VehicleAudio::ShiftProgress(), VehicleAudio::CentsPerSecond(),
					VehicleAudio::ActiveVoices(), VehicleAudio::PeakVoices(), VehicleAudio::IntervalChanges(),
					(unsigned)(AudioDelta(submits, s_prevAudioSubmits) / window), VehicleAudio::Failures(),
					VehicleAudio::AudibleCuts(), VehicleAudio::AudibleStarts(), VehicleAudio::Drains());
				int swaps = VehicleAudio::NodeSwaps();
				Log("sim: profile pitch %.3f..%.3f restarts %.1f/s node swaps %.1f/s", lowSpeed, highSpeed,
					AudioDelta(acquires, s_prevAudioAcquires) / window,
					AudioDelta((unsigned)swaps, (unsigned)s_prevAudioSwaps) / window);
				s_prevAudioAcquires = acquires;
				s_prevAudioSwaps = swaps;
				s_prevAudioSubmits = submits;
			}
		}
	}
}
