#ifndef HORSE_MOVEMENT_TRACE_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "HorseWhistle.h"
#include "Log.h"
#endif
#include "HorseMovementTrace.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace Drivables::HorseMovementTrace
{
	constexpr unsigned kCapacity = 512;
	constexpr float kInterval = .25f, kDuration = 120;
	struct Sequence
	{
		std::uintptr_t identity = 0;
		unsigned state = 0;
		float frequency = 0, phase = 0;
		char name[128] = {};
	};
	struct Row
	{
		Event event = Event::Sample;
		double wall = 0;
		float elapsed = 0, x = 0, y = 0, z = 0, speedAV = 0;
		float clock = 0, movementMult = 0, turboMult = 0;
		unsigned loaded = 0, life = 0, cell = 0, preference = 0, published = 0, forced = 0;
		unsigned forcing = 0, stop = 0, path = 0, failed = 0, waiting = 0;
		std::uintptr_t animation = 0;
		Sequence move, retained, idle;
	};
	using Clock = std::chrono::steady_clock;
	static Row s_rows[kCapacity];
	static unsigned s_horse, s_count, s_saved, s_attempted, s_serial, s_epoch;
	static float s_elapsed, s_poll;
	static bool s_busy;
	static char s_path[128];
	static Clock::time_point s_start;

	static Sequence CaptureSequence(const NiControllerSequence* sequence)
	{
		Sequence result;
		if (!sequence) return result;
		result.identity = reinterpret_cast<std::uintptr_t>(sequence);
		result.state = sequence->state;
		result.frequency = sequence->frequency;
		result.phase = sequence->lastScaledTime;
		if (sequence->sequenceName) {
			std::strncpy(result.name, sequence->sequenceName, sizeof(result.name) - 1);
			for (char& c : result.name) if (c == '"' || c == '\n' || c == '\r') c = ' ';
		}
		return result;
	}

	static void Capture(Event event)
	{
		if (s_busy || !s_horse || s_count == kCapacity) return;
		struct Guard { Guard() { s_busy = true; } ~Guard() { s_busy = false; } } guard;
		unsigned epoch = s_epoch, horseID = s_horse;
		Row row;
		row.event = event;
		row.elapsed = s_elapsed;
		row.wall = std::chrono::duration<double>(Clock::now() - s_start).count();
		Actor* horse = ResolveWhistleHorse(horseID);
		if (horse && !horse->IsDeleted() && !horse->GetDisabled()) {
			row.speedAV = horse->avOwner.GetActorValue(kAVCode_SpeedMult);
			if (epoch != s_epoch) return;
			horse = ResolveWhistleHorse(horseID);
			if (!horse || horse->IsDeleted() || horse->GetDisabled()) return;
			row.x = horse->position.x; row.y = horse->position.y; row.z = horse->position.z;
			row.life = horse->lifeState;
			row.cell = horse->parentCell ? horse->parentCell->refID : 0;
			if (const auto* mover = horse->actorMover) {
				row.preference = mover->movementFlags1;
				row.published = mover->movementFlags2;
				row.forced = mover->forcedMovementFlags;
				row.forcing = mover->forcedMoveMode;
				row.stop = mover->byte72;
				row.path = mover->pathHandler != nullptr;
				row.failed = mover->bPathingFailed;
				row.waiting = mover->bWaitingOnPath;
			}
			auto* process = horse->baseProcess;
			auto* data = process && process->processLevel == 0 ? process->GetAnimData() : nullptr;
			if (epoch != s_epoch || ResolveWhistleHorse(horseID) != horse) return;
			if (horse->baseProcess != process) return;
			if (data && data->actor == horse && data->nSceneRoot && data->controllerMngr) {
				row.loaded = 1;
				row.animation = reinterpret_cast<std::uintptr_t>(data);
				row.clock = data->timePassed;
				//0x494390 consumes +0x10c and +0x114 when calculating native root motion.
				row.movementMult = data->movementSpeedMult;
				row.turboMult = data->turboSpeedMult;
				row.move = CaptureSequence(data->animSequence[AnimData::kSequence_Movement]);
				row.retained = CaptureSequence(data->animSeq100);
				row.idle = CaptureSequence(data->idleAnim ? data->idleAnim->agSequence : nullptr);
			}
		}
		s_rows[s_count++] = row;
	}

	static void Flush(const char* reason)
	{
		if (!s_horse || !s_count || s_count == s_saved) return;
		if (s_count == s_attempted) return;
		s_attempted = s_count;
		FILE* file = std::fopen(s_path, "w");
		bool saved = false;
		if (file) {
			std::fprintf(file, "#horse_movement_trace,1\n#horse,%08X\n#reason,%s\n#events,0=sample 1=before-pet 2=finished-pet 3=cancelled-pet\n", s_horse, reason);
			std::fputs("event,wall_s,game_s,loaded,cell,life,x,y,z,speed_av,animation,actor_clock,movement_mult,turbo_mult,preference,published,forced,forcing,stop_requested,path_present,path_failed,path_waiting", file);
			for (const char* slot : { "move", "retained", "idle" })
				std::fprintf(file, ",%s_identity,%s_state,%s_frequency,%s_phase,%s_name", slot, slot, slot, slot, slot);
			std::fputc('\n', file);
			for (unsigned i = 0; i < s_count; ++i) {
				const auto& row = s_rows[i];
				std::fprintf(file, "%u,%.6f,%.6f,%u,%08X,%u,%.6f,%.6f,%.6f,%.6f,%llu,%.6f,%.6f,%.6f,%08X,%08X,%08X,%u,%u,%u,%u,%u",
					static_cast<unsigned>(row.event), row.wall, row.elapsed, row.loaded, row.cell, row.life,
					row.x, row.y, row.z, row.speedAV, static_cast<unsigned long long>(row.animation),
					row.clock, row.movementMult, row.turboMult, row.preference, row.published, row.forced,
					row.forcing, row.stop, row.path, row.failed, row.waiting);
				for (const Sequence* sequence : { &row.move, &row.retained, &row.idle })
					std::fprintf(file, ",%llu,%u,%.6f,%.6f,\"%s\"", static_cast<unsigned long long>(sequence->identity),
						sequence->state, sequence->frequency, sequence->phase, sequence->name);
				std::fputc('\n', file);
			}
			saved = std::ferror(file) == 0;
			if (std::fclose(file) != 0) saved = false;
		}
		if (saved) s_saved = s_count;
		Log("horse movement trace: %s %s rows %u (%s)", saved ? "saved" : "SAVE FAILED", s_path, s_count, reason);
	}

	void Reset()
	{
		++s_epoch;
		Flush("reset");
		s_horse = s_count = s_saved = s_attempted = 0;
		s_elapsed = s_poll = 0;
	}
	void Begin(unsigned horse)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!horse || s_busy) return;
		if (s_horse != horse || s_count == kCapacity || s_elapsed >= kDuration) {
			Reset();
			s_horse = horse;
			s_start = Clock::now();
			auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
			std::snprintf(s_path, sizeof(s_path), "drivables_horse_movement_%lld_%u.csv", static_cast<long long>(stamp), ++s_serial);
			Log("horse movement trace: recording %08X to %s for %.0fs", horse, s_path, kDuration);
		}
		Capture(Event::BeforePet);
	}
	void Mark(unsigned horse, Event event)
	{
		if (horse == s_horse) Capture(event);
	}
	void Update(float dt, bool gameplay)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!s_horse || s_busy) return;
		if (!gameplay) { Flush("paused"); return; }
		if (!std::isfinite(dt) || dt <= 0) return;
		s_elapsed += dt;
		s_poll += dt;
		if (s_poll >= kInterval) { s_poll = 0; Capture(Event::Sample); }
		if (s_count == kCapacity || s_elapsed >= kDuration) Reset();
	}
}
