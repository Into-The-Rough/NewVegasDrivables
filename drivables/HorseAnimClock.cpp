#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameProcess.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "HorseAnimClock.h"
#include "Log.h"
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstring>

namespace HorseAnimClock
{
	static CallDetour s_loop;
	static CallDetour s_idleLoop;
	static std::atomic<unsigned> s_corrections{0};
	using SetTimePassed = void(__thiscall*)(BSAnimGroupSequence*, float, bool);
	//gait loops a living mount is played at its own rate, entries are written once and published by the count
	static char s_driven[96][128];
	static std::atomic<unsigned> s_drivenCount{0};

	static bool DrivenLoop(const char* name)
	{
		unsigned count = s_drivenCount.load(std::memory_order_acquire);
		for (unsigned i = 0; i < count; ++i)
			if (!_stricmp(s_driven[i], name)) return true;
		return false;
	}

	void DriveLoop(const NiControllerSequence* sequence)
	{
		const char* name = sequence ? sequence->sequenceName : nullptr;
		if (!name || !*name || sequence->cycleType != NiControllerSequence::kCycle_Loop
			|| std::strlen(name) >= sizeof(s_driven[0]) || DrivenLoop(name)) return;
		unsigned count = s_drivenCount.load(std::memory_order_relaxed);
		if (count >= sizeof(s_driven) / sizeof(s_driven[0])) return;
		std::memcpy(s_driven[count], name, std::strlen(name) + 1);
		s_drivenCount.store(count + 1, std::memory_order_release);
		Log("horse clock: gait loop %u %s", count + 1, name);
	}

	static bool OwnedLoop(const char* name)
	{
		if (DrivenLoop(name)) return true;
		const char* path = !_strnicmp(name, "Meshes\\", 7) ? name + 7 : name;
		constexpr char cycle[] = "characters\\_male\\idleanims\\drivables\\cyclist_pack\\SpecialIdle_DrvCy_";
		if (!_strnicmp(path, cycle, sizeof(cycle) - 1)) {
			const char* clip = path + sizeof(cycle) - 1;
			return !_stricmp(clip, "Seated.kf") || !_stricmp(clip, "Standing.kf");
		}
		constexpr char horse[] = "Drivables\\HAP_Horse\\Locomotion\\";
		if (!_strnicmp(name, horse, sizeof(horse) - 1)) return true;
		const char* horseName = !_strnicmp(name, "Meshes\\", 7) ? name + 7 : name;
		constexpr char swim[] = "Drivables\\HAP_Horse\\Actions\\";
		if (!_strnicmp(horseName, swim, sizeof(swim) - 1)) {
			const char* clip = horseName + sizeof(swim) - 1;
			return !_stricmp(clip, "swim_forward.kf") || !_stricmp(clip, "swim_idle.kf")
				|| !_stricmp(clip, "turn_left.kf") || !_stricmp(clip, "turn_right.kf");
		}
		constexpr char rider[] = "Meshes\\characters\\_male\\idleanims\\drivables\\horse_pack\\SpecialIdle_DrvHorse_Rider_";
		if (_strnicmp(name, rider, sizeof(rider) - 1)) return false;
		const char* clip = name + sizeof(rider) - 1;
		static constexpr const char* gaits[] = {
			"Idle.kf", "Walk.kf", "WalkBack.kf", "WalkLeft.kf", "WalkRight.kf",
			"Trot.kf", "TrotLeft.kf", "TrotRight.kf",
			"Canter.kf", "CanterLeft.kf", "CanterRight.kf",
			"Gallop.kf", "GallopLeft.kf", "GallopRight.kf",
			"Sprint.kf", "SprintLeft.kf", "SprintRight.kf", "SwimForward.kf", "SwimIdle.kf",
			"TurnLeft.kf", "TurnRight.kf"};
		for (const char* gait : gaits)
			if (!_stricmp(clip, gait)) return true;
		return false;
	}

	static float RewindTime(const BSAnimGroupSequence* sequence, float time, bool interpolators)
	{
		if (!sequence || interpolators || sequence->cycleType != NiControllerSequence::kCycle_Loop
			|| sequence->state != NiControllerSequence::kState_Animating
			|| sequence->partnerSequence || sequence->destFrame != -FLT_MAX
			|| !std::isfinite(sequence->frequency) || sequence->frequency <= 0.001f
			|| sequence->frequency == 1.0f || !sequence->sequenceName) return time;
		if (!OwnedLoop(sequence->sequenceName)) return time;
		float duration = sequence->endKeyTime - sequence->beginKeyTime;
		float rewind = sequence->offset - (sequence->beginKeyTime + time);
		if (!std::isfinite(duration) || duration <= 0.01f || !std::isfinite(rewind)
			|| std::fabs(rewind - duration) > 0.001f) return time;
		//animation::update rewinds one authored cycle, but the setter takes unscaled time.
		float corrected = sequence->offset - rewind / sequence->frequency - sequence->beginKeyTime;
		return std::isfinite(corrected) ? corrected : time;
	}

	static void __fastcall LoopRewind(BSAnimGroupSequence* sequence, void*, float time, bool interpolators)
	{
		float corrected = RewindTime(sequence, time, interpolators);
		if (corrected != time) s_corrections.fetch_add(1, std::memory_order_relaxed);
		reinterpret_cast<SetTimePassed>(s_loop.GetOverwrittenAddr())(sequence, corrected, interpolators);
	}
	static void __fastcall IdleLoopRewind(BSAnimGroupSequence* sequence, void*, float time, bool interpolators)
	{
		float corrected = RewindTime(sequence, time, interpolators);
		if (corrected != time) s_corrections.fetch_add(1, std::memory_order_relaxed);
		reinterpret_cast<SetTimePassed>(s_idleLoop.GetOverwrittenAddr())(sequence, corrected, interpolators);
	}

	unsigned LoopCorrections() { return s_corrections.load(std::memory_order_relaxed); }
	bool RiderLoopReady() { return s_idleLoop.GetOverwrittenAddr() != 0; }

	float SourcePhaseOffset(Actor* actor)
	{
		AnimData* data = actor && actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
		NiControllerSequence* sequence = data ? data->animSequence[AnimData::kSequence_Movement] : nullptr;
		NiTextKeyExtraData* keys = sequence ? sequence->textKeyData : nullptr;
		if (!keys || !keys->m_pKeys || keys->m_uiNumKeys > 64) return 0;
		for (unsigned i = 0; i < keys->m_uiNumKeys; ++i) {
			const auto& key = keys->m_pKeys[i];
			const char* name = key.m_kText.Get();
			if (name && !std::strcmp(name, "drv:source_phase") && std::isfinite(key.m_fTime)
				&& key.m_fTime >= 0 && key.m_fTime < sequence->endKeyTime - sequence->beginKeyTime)
				return key.m_fTime;
		}
		return 0;
	}

	void SeedPhase(NiControllerSequence* sequence, float target, float clock)
	{
		if (!sequence || !std::isfinite(target) || !std::isfinite(clock)
			|| clock == FLT_MAX || clock == -FLT_MAX
			|| target < sequence->beginKeyTime || target > sequence->endKeyTime
			|| !std::isfinite(sequence->frequency) || sequence->frequency <= 0.001f) return;
		float offset = target / sequence->frequency - clock;
		if (!std::isfinite(offset)) return;
		if (sequence->lastTime != -FLT_MAX) {
			if (!std::isfinite(sequence->lastTime) || !std::isfinite(sequence->offset)
				|| !std::isfinite(sequence->weightedLastTime) || !std::isfinite(sequence->lastScaledTime)) return;
			sequence->lastTime += offset - sequence->offset;
			sequence->weightedLastTime += target - sequence->lastScaledTime;
		}
		sequence->offset = offset;
		sequence->lastScaledTime = target;
	}

	static bool SetBlendFrame(BSAnimGroupSequence* sequence, float target)
	{
		if (sequence->state != NiControllerSequence::kState_TransDest || sequence->partnerSequence
			|| sequence->destFrame == -FLT_MAX || !std::isfinite(sequence->destFrame)
			|| !std::isfinite(target) || !std::isfinite(sequence->beginKeyTime)
			|| !std::isfinite(sequence->endKeyTime) || target < sequence->beginKeyTime
			|| target > sequence->endKeyTime || !std::isfinite(sequence->frequency)
			|| sequence->frequency <= 0.001f) return false;
		float input = target / sequence->frequency;
		if (!std::isfinite(input)) return false;
		//0xa34ba0 samples destframe unscaled, then uses it to rebase offset on blend completion.
		//0xa30970 advances +38 from +34; seed both so native completion preserves this phase.
		sequence->destFrame = input;
		sequence->lastTime = input;
		sequence->weightedLastTime = target;
		//leave the displayed sample for native update's wrap/event-cursor comparison.
		return true;
	}

	bool BlendPhase(BSAnimGroupSequence* sequence, float target)
	{
		return sequence && sequence->cycleType == NiControllerSequence::kCycle_Loop && SetBlendFrame(sequence, target);
	}

	void SeedJump(BSAnimGroupSequence* sequence, float target, float clock)
	{
		if (!sequence || sequence->cycleType != NiControllerSequence::kCycle_Clamp || sequence->partnerSequence) return;
		if (sequence->state == NiControllerSequence::kState_TransDest) {
			SetBlendFrame(sequence, target);
		} else if (sequence->destFrame == -FLT_MAX && (sequence->state == NiControllerSequence::kState_Animating || sequence->state == NiControllerSequence::kState_EaseIn)) {
			SeedPhase(sequence, target, clock);
		}
	}

	static bool RunningJump(const BSAnimGroupSequence* sequence)
	{
		return sequence && sequence->cycleType == NiControllerSequence::kCycle_Clamp
			&& sequence->state == NiControllerSequence::kState_Animating
			&& !sequence->partnerSequence && sequence->destFrame == -FLT_MAX
			&& std::isfinite(sequence->offset) && sequence->offset != -FLT_MAX
			&& sequence->lastTime >= 0 && sequence->lastTime < sequence->endKeyTime
			&& sequence->weightedLastTime == sequence->lastScaledTime
			&& std::isfinite(sequence->endKeyTime) && sequence->lastScaledTime > 0
			&& sequence->lastScaledTime < sequence->endKeyTime;
	}

	static void AlignJumpTime(BSAnimGroupSequence* sequence)
	{
		//0x493800 checks clock + offset for expiry, 0xa30970 advances from lasttime
		sequence->offset += sequence->lastScaledTime - sequence->lastTime;
		sequence->lastTime = sequence->lastScaledTime;
	}

	float JumpFlightRate(BSAnimGroupSequence* horse, BSAnimGroupSequence* rider, float airborneSeconds)
	{
		constexpr float normalFlight = 1.04f;
		constexpr float landingTail = 0.30f;
		constexpr float easeSeconds = 0.12f;
		constexpr float minimumRate = 0.18f;
		if (!(airborneSeconds > normalFlight) || !RunningJump(horse) || !RunningJump(rider)) return 1.0f;
		float remaining = std::fmin(horse->endKeyTime - horse->lastScaledTime, rider->endKeyTime - rider->lastScaledTime);
		if (remaining >= landingTail) return 1.0f;
		AlignJumpTime(horse);
		AlignJumpTime(rider);
		float t = std::fmin(1.0f, (landingTail - remaining) / easeSeconds);
		return 1.0f - (1.0f - minimumRate) * t * t * (3.0f - 2.0f * t);
	}

	bool CarryPhase(BSAnimGroupSequence* sequence, float target)
	{
		if (!sequence || sequence->state != NiControllerSequence::kState_Animating
			|| sequence->partnerSequence || sequence->destFrame != -FLT_MAX
			|| sequence->lastTime == -FLT_MAX || !std::isfinite(target)
			|| target < sequence->beginKeyTime || target > sequence->endKeyTime
			|| !std::isfinite(sequence->weightedLastTime) || !std::isfinite(sequence->lastScaledTime)) return false;
		//settimepassed only changes the offset; computescaledtime advances from +38,
		//not the displayed +3c. seek the accumulator without restarting the native blend.
		sequence->weightedLastTime += target - sequence->lastScaledTime;
		sequence->lastScaledTime = target;
		return true;
	}

	void InitHooks()
	{
		static bool attempted = false;
		if (attempted) return;
		attempted = true;
		bool installed = s_loop.ReplaceCall(0x492B02, (UInt32)LoopRewind);
		Log("horse clock: full-loop rewind %s original %08X", installed ? "chained" : "unavailable",
			installed ? s_loop.GetOverwrittenAddr() : 0);
		//specialidle uses action times 2-1 here; only full-cycle rewinds pass the shared guard.
		installed = s_idleLoop.ReplaceCall(0x49280A, (UInt32)IdleLoopRewind);
		Log("horse clock: rider-loop rewind %s original %08X", installed ? "chained" : "unavailable",
			installed ? s_idleLoop.GetOverwrittenAddr() : 0);
	}
}
