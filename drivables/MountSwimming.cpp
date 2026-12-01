#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "MountSwimming.h"
#include "RideContinuation.h"
#include "HorseMount.h"
#include "LivingMount.h"
#include "MountSwimPolicy.h"
#include "../audio/SoundPlayback.h"
#include "Log.h"
#include <cmath>

namespace Drivables
{
	bool ActorInWater(Actor* actor);
	const char* LivingMountSlotText(Actor* mount);
	void PlayRandomFromFolder(const char* folder, float vol, const NiVector3* at);
}
namespace Drivables::MountSwimming
{
	bool Observe(State& state, Actor* mount)
	{
		bool mountSwimming = ActorInWater(mount);
		bool changed = mountSwimming != state.livingMountSwimming;
		state.entered = mountSwimming && changed;
		state.left = !mountSwimming && changed;
		if (mountSwimming != state.livingMountSwimming) {
			state.livingMountSwimming = mountSwimming;
			Log("mount: %s at z %.1f", mountSwimming ? "swimming" : "back on its feet",
				mount->position.z);
		}
		//the actor's swim flag picks human swim variants for the movement groups, an
		//anim override pack put the player's swim clips on the horse skeleton and
		//nothing clears the flag on a restrained mount. our swim loops own the water
		if (mount->isSwimming) mount->isSwimming = 0;
		return changed;
	}

	void Update(State& state, Actor* mount, UInt8& solo, bool& soundAirborne,
		UInt8 currentGroup, float speed, float steer, float dt, float normalSpeed,
		bool impactAudio, const SoundPlayback::Source& source, Sound& loop, float loopGain, float depth)
	{
		bool mountSwimming = state.livingMountSwimming;
		bool swimEdge = state.entered;
		state.entered = false;
		auto continuation = RideContinuation::Capture(mount);
		//the churn loop follows the water the horse sits in, so a bank fades it out
		//rather than cutting it, treading quiet and a full stroke loud
		float immersion = std::isfinite(depth) ? std::fmin(1.0f, std::fmax(0.f, depth / 100.0f)) : 0;
		float pace = std::fmin(1.0f, std::fabs(speed) / MountSwimPolicy::Speed(normalSpeed));
		float target = loopGain <= 0 ? 0 : mountSwimming ? std::pow(10.0f, (-20.0f + 14.0f * pace) / 20)
														 : immersion * immersion * 0.1f;
		float fade = std::fmin(1.0f, dt / 0.8f);
		state.loopLevel += (target - state.loopLevel) * fade;
		if (!state.loopOn && (mountSwimming || immersion > 0.5f) && loopGain > 0) {
			SoundPlayback::StartLoopFile(source, &loop, "Data\\Sound\\fx\\drivables\\hap_horse\\water\\swim\\swim_lp.wav", 0);
			state.loopOn = loop.soundKey != 0xFFFFFFFF;
			if (!RideContinuation::Current(continuation)) return;
			Log("mount: swim loop %s", state.loopOn ? "started" : "unavailable");
		}
		if (state.loopOn) {
			if (target <= 0 && state.loopLevel < 0.01f) Stop(state, loop, !source.ai);
			else SoundPlayback::SetLoopVolDb(source, loop,
				20.0f * std::log10(std::fmax(0.001f, state.loopLevel) * std::fmax(0.001f, loopGain)));
		}
		if (state.left) {
			state.left = false;
			PlayRandomFromFolder("Data\\Sound\\fx\\drivables\\hap_horse\\water\\", 0.35f, nullptr);
			if (!RideContinuation::Current(continuation)) return;
			Log("mount: climbs out of the water");
		}
		//afloat, the gait is a swim loop over the held idle picked from the motion,
		//any transition or turn clip in flight is dropped first
		if (mountSwimming) {
			if (solo != 0xFF) {
				auto continuation = RideContinuation::Capture(mount);
				HorseMount::StopSoloClip(mount);
				if (!RideContinuation::Current(continuation)) return;
				solo = 0xFF;
			}
			//a drop into deep water lands as the splash clip, the loops wait for it. the
			//airborne mark is spent here so the walk out is not greeted by a landing thud
			//the slot switch from the jump loop to idle a frame later would kill the clip,
			//so the sound goes now and the clip waits for the slot to settle
			if (swimEdge && soundAirborne) {
				soundAirborne = false;
				state.livingMountSplashPending = 0.8f;
				//the vanilla footstep water jump files, loose, through the file player. flat,
				//not placed: the horse sits a hundred units under the surface while it swims
				//and a one-shot placed there is unheard
				if (!impactAudio)
					PlayRandomFromFolder("Data\\Sound\\fx\\drivables\\hap_horse\\water\\", 1.0f, nullptr);
				if (!RideContinuation::Current(continuation)) return;
				Log("mount: splash into the water");
			} else if (swimEdge) {
				PlayRandomFromFolder("Data\\Sound\\fx\\drivables\\hap_horse\\water\\", 0.5f, nullptr);
				if (!RideContinuation::Current(continuation)) return;
				Log("mount: wades into the water");
			}
			if (state.livingMountSplashPending > 0) {
				state.livingMountSplashPending -= dt;
				bool slotIdle = currentGroup == LivingMount::kIdleGroup || currentGroup == 0xFF;
				bool requested = slotIdle && !swimEdge && !HorseMount::SoloClipActive(mount)
					&& HorseMount::PlaySoloClip(mount, HorseMount::kSoloSwimEnter);
				if (!RideContinuation::Current(continuation)) return;
				if (requested) {
					state.livingMountSwimEnter = HorseMount::SoloClipSeconds(HorseMount::kSoloSwimEnter);
					state.livingMountSwimClip = HorseMount::kSoloSwimEnter;
					state.livingMountSwimSwitch = 0.4f;
					state.livingMountSplashPending = 0;
					Log("mount: splash clip playing, %s", LivingMountSlotText(mount));
				}
				else if (state.livingMountSplashPending <= 0)
					Log("mount: splash clip skipped, %s", LivingMountSlotText(mount));
			}
			if (!RideContinuation::Current(continuation)) return;
			if (state.livingMountSwimEnter > 0) {
				state.livingMountSwimEnter -= dt;
				if (!HorseMount::SoloClipActive(mount)
					&& state.livingMountSwimEnter < HorseMount::SoloClipSeconds(HorseMount::kSoloSwimEnter) - 0.3f)
					state.livingMountSwimEnter = 0;
			}
			//a turning loop lets go at a lighter rein than it took, so a view steer
			//hovering at half lock does not flip the loop every switch window
			bool turningLoop = state.livingMountSwimClip == HorseMount::kSoloSwimLeft
				|| state.livingMountSwimClip == HorseMount::kSoloSwimRight;
			float turnRein = turningLoop ? 0.3f : 0.5f;
			UInt8 want = std::fabs(speed) < 8.0f ? (UInt8)HorseMount::kSoloSwimIdle
				: speed < 0 ? (UInt8)HorseMount::kSoloSwimBack
				: steer > turnRein ? (UInt8)HorseMount::kSoloSwimRight
				: steer < -turnRein ? (UInt8)HorseMount::kSoloSwimLeft
				: (UInt8)HorseMount::kSoloSwimForward;
			state.livingMountSwimSwitch -= dt;
			bool playing = HorseMount::SoloClipActive(mount);
			if (state.livingMountSwimEnter <= 0 && state.livingMountSplashPending <= 0
				&& (want != state.livingMountSwimClip || !playing)
				&& state.livingMountSwimSwitch <= 0) {
				if (playing) {
					auto continuation = RideContinuation::Capture(mount);
					HorseMount::StopSoloClip(mount);
					if (!RideContinuation::Current(continuation)) return;
				}
				bool requested = HorseMount::PlaySoloClip(mount, want);
				if (!RideContinuation::Current(continuation)) return;
				if (requested) {
					state.livingMountSwimClip = want;
					state.livingMountSwimSwitch = 0.4f;
					Log("mount: %s at %.0f u/s", HorseMount::SoloClipName(want), std::fabs(speed));
				}
				else state.livingMountSwimSwitch = 0.25f;
			}
			if (!RideContinuation::Current(continuation)) return;
			if (state.livingMountSwimClip == HorseMount::kSoloSwimForward)
				HorseMount::HoldSoloClipRate(mount, HorseMount::kSoloSwimForward,
					MountSwimPolicy::Frequency(speed, normalSpeed));
		}
		else if (state.livingMountSwimClip != 0xFF) {
			auto continuation = RideContinuation::Capture(mount);
			HorseMount::StopSoloClip(mount);
			if (!RideContinuation::Current(continuation)) return;
			state.livingMountSwimClip = 0xFF;
			state.livingMountSwimEnter = 0;
			state.livingMountSplashPending = 0;
		}
	}

	void Stop(State& state, Sound& loop, bool tracePlayer)
	{
		SoundPlayback::StopLoopHandle(tracePlayer, loop);
		state.loopOn = false;
		state.loopLevel = 0;
	}
}
