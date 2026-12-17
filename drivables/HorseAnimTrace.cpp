#include "HorseAnimTrace.h"
#include "HorseResumeTrace.h"
#include "Log.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <new>
#include <initializer_list>

namespace HorseAnimTrace
{
	using Clock = std::chrono::steady_clock;
	constexpr unsigned kNames = 256;
	constexpr unsigned kNameLength = 260;
	static Frame* s_rows;
	static Frame s_pending;
	static bool s_hasPending, s_attempted;
	static unsigned s_count, s_dropped, s_horse, s_serial, s_names, s_nameOverflow;
	static unsigned s_lastClip[kSequenceSlots];
	static char s_clips[kNames][kNameLength];
	static char s_path[128];
	static Clock::time_point s_start, s_previous;

	static Clock::time_point s_entry, s_lastEntry;
	static unsigned s_pass, s_pendingPass;

	UpdateScope::UpdateScope() : pass(++s_pass)
	{
		s_entry = Clock::now();
	}

	UpdateScope::~UpdateScope()
	{
		if (pass != s_pass || pass != s_pendingPass || !s_hasPending) return;
		s_pending.updateMs = std::chrono::duration<double, std::milli>(Clock::now() - s_entry).count();
	}

	void RecordCamera(Frame& frame, unsigned flags)
	{
		++frame.cameraCalls;
		frame.cameraFlags = flags;
		frame.cameraElapsed = std::chrono::duration<double>(Clock::now() - s_start).count();
	}

	static void Commit()
	{
		if (!s_hasPending) return;
		s_rows[s_count++] = s_pending;
		s_hasPending = false;
	}

	Frame* Current()
	{
		return s_hasPending && s_pending.playing ? &s_pending : nullptr;
	}

	Frame* Current(unsigned horse)
	{
		return horse && horse == s_horse ? Current() : nullptr;
	}

	unsigned Clip(unsigned slot, const char* name)
	{
		if (!Current() || slot >= kSequenceSlots || !name || !*name) return 0;
		unsigned last = s_lastClip[slot];
		if (last && std::strncmp(s_clips[last], name, kNameLength - 1) == 0) return last;
		for (unsigned i = 1; i < s_names; ++i)
			if (std::strncmp(s_clips[i], name, kNameLength - 1) == 0)
				return s_lastClip[slot] = i;
		if (s_names == kNames) {
			++s_nameOverflow;
			return 0;
		}
		unsigned id = s_names++;
		std::strncpy(s_clips[id], name, kNameLength - 1);
		s_clips[id][kNameLength - 1] = 0;
		return s_lastClip[slot] = id;
	}

	void Carry(float before, float after)
	{
		if (Frame* frame = Current()) {
			if (!frame->carries) frame->carryBefore = before;
			frame->carryAfter = after;
			++frame->carries;
		}
	}

	static void WritePoint(FILE* file, const Point& point)
	{
		std::fprintf(file, ",%.6f,%.6f,%.6f", point.x, point.y, point.z);
	}

	void End(const char* reason)
	{
#if defined(DRIVABLES_BUILD_MODE) && DRIVABLES_BUILD_MODE == 0
		HorseResumeTrace::End(reason);
#endif
		if (!s_rows) return;
		Commit();
		FILE* file = std::fopen(s_path, "w");
		bool saved = false;
		if (file) {
			std::fprintf(file, "#horse_anim_trace,10\n#horse,%08X\n#end,%s\n#rows,%u\n#dropped,%u\n#name_overflow,%u\n",
				s_horse, reason, s_count, s_dropped, s_nameOverflow);
			std::fprintf(file, "#build,%s %s\n", __DATE__, __TIME__);
			for (unsigned i = 1; i < s_names; ++i) {
				std::fprintf(file, "#clip,%u,\"", i);
				for (const char* c = s_clips[i]; *c; ++c) {
					if (*c == '"') std::fputc('"', file);
					std::fputc(*c == '\n' || *c == '\r' ? ' ' : *c, file);
				}
				std::fputs("\"\n", file);
			}
			std::fputs("frame,playing,control,visual_calls,pelvis_valid,third_person,elapsed_s,update_wall_ms,game_dt,drive_dt,speed_units_s,heading_rad,yaw_rate_deg_s,group,grounded,airborne,controller_valid,takeoff,action,desired_clip,carry_pending,carries,carry_before,carry_after,horse_x,horse_y,horse_z,saddle_x,saddle_y,saddle_z,pivot_x,pivot_y,pivot_z,pelvis_x,pelvis_y,pelvis_z", file);
			const char* slots[] = { "horse_move", "horse_action", "rider" };
			const char* fields[] = { "token", "clip", "state", "cycle", "clock", "frequency", "begin", "end", "sample", "accumulated", "offset", "weight", "last_time", "destination", "blend_end", "partner" };
			for (const char* slot : slots)
				for (const char* field : fields) std::fprintf(file, ",%s_%s", slot, field);
			std::fputs(",life_waiting_for_pivot", file);
			for (unsigned node = 0; node < kNeckNodes; ++node) {
				std::fprintf(file, ",neck%u_token", node);
				for (unsigned row = 0; row < 3; ++row)
					for (unsigned col = 0; col < 3; ++col) std::fprintf(file, ",neck%u_r%u%u", node, row, col);
			}
			std::fputs(",inertia_enabled,inertia_owner_eligible,inertia_update,inertia_eligible,inertia_updated,inertia_apply,sway_result,sway_attempts,sway_before_valid,inertia_pitch,inertia_roll,inertia_ax,inertia_ay,sway_gain,sway_max_miss", file);
			for (unsigned pass = 0; pass < 2; ++pass)
				for (unsigned node = 0; node < (pass ? kAdjustedNodes : kRiderNodes); ++node) {
					const char* prefix = pass ? "rider_before" : "rider_joint";
					std::fprintf(file, ",%s%u_token", prefix, node);
					for (unsigned row = 0; row < 3; ++row)
						for (unsigned col = 0; col < 3; ++col) std::fprintf(file, ",%s%u_r%u%u", prefix, node, row, col);
				}
			std::fputs(",head_blend_token,head_blend_flags,head_blend_count,head_blend_captured,head_blend_high,head_blend_next,head_blend_threshold,head_look_valid,head_look_allowed,head_look_active,head_look_ending", file);
			for (unsigned i = 0; i < kHeadContributors; ++i)
				for (const char* field : { "token", "slot", "owners", "priority", "weight", "normalized", "ease", "time" })
					std::fprintf(file, ",head_blend%u_%s", i, field);
			std::fputs(",steering_captured,camera_captured,view_steer,free_look,look_back,heading_before_rad,heading_after_rad,command_steer,command_forward,command_reverse,command_brake,sweep_yaw_deg_s,key_steer,throttle,view_before_rad,view_after_rad,view_cone_deg,look_hold_s,turn_attack_s,turn_release_s,turn_capacity_deg_s,pivot_demand,slope_pitch_rad,slope_roll_rad,motion_enabled,motion_eligible,motion_active,motion_fading,motion_busy,motion_cancel,motion_gait,current_clip,carry_verify,action_stopping,pending_action,bend,bend_velocity,bend_dead_zone", file);
			for (const char* side : {"rein_l", "rein_r"}) {
				std::fprintf(file, ",%s_applied", side);
				for (const char* point : {"target", "grip", "guide", "bit"})
					for (const char* axis : {"x", "y", "z"}) std::fprintf(file, ",%s_%s_%s", side, point, axis);
				for (unsigned row = 0; row < 3; ++row)
					for (unsigned col = 0; col < 3; ++col) std::fprintf(file, ",%s_grip_r%u%u", side, row, col);
				for (unsigned joint = 0; joint < kFingerJoints; ++joint)
					for (const char* axis : {"x", "y", "z"})
						if (joint % 3) std::fprintf(file, ",%s_finger%u%u_%s", side, joint / 3, joint % 3, axis);
						else std::fprintf(file, ",%s_finger%u_%s", side, joint / 3, axis);
				for (const char* axis : {"x", "y", "z"}) std::fprintf(file, ",%s_hand_%s", side, axis);
				for (unsigned row = 0; row < 3; ++row)
					for (unsigned col = 0; col < 3; ++col) std::fprintf(file, ",%s_hand_r%u%u", side, row, col);
			}
			std::fputs(",neck_x,neck_y,neck_z,head_x,head_y,head_z", file);
			std::fputs(",loop_interval_ms,drivables_ms,lanes_ms,blockers_ms,camera_elapsed_s,camera_calls,camera_flags,camera_token,camera_x,camera_y,camera_z", file);
			for (unsigned i = 0; i < 9; ++i) std::fprintf(file, ",camera_r%u%u", i / 3, i % 3);
			std::fputc('\n', file);
			for (unsigned i = 0; i < s_count; ++i) {
				const Frame& f = s_rows[i];
				std::fprintf(file, "%u,%u,%u,%u,%u,%u,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%u,%u,%u,%u,%u,%u,%u,%u,%u,%.6f,%.6f",
					f.frame, f.playing, f.control, f.visualCalls, f.pelvisValid, f.thirdPerson,
					f.elapsed, f.wallMs, f.gameDt, f.driveDt, f.speed, f.heading, f.yawRate,
					f.group, f.grounded, f.airborne, f.controllerValid, f.takeoff, f.action,
					f.desiredClip, f.carryPending, f.carries, f.carryBefore, f.carryAfter);
				WritePoint(file, f.horse);
				WritePoint(file, f.saddle);
				WritePoint(file, f.pivot);
				WritePoint(file, f.pelvis);
				for (const Sequence& seq : f.sequence)
					std::fprintf(file, ",%llu,%u,%u,%u,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%llu",
						static_cast<unsigned long long>(seq.token), seq.clip, seq.state, seq.cycle,
						seq.clock, seq.frequency, seq.begin, seq.end, seq.sample, seq.accumulated, seq.offset, seq.weight,
						seq.lastTime, seq.destination, seq.blendEnd, static_cast<unsigned long long>(seq.partner));
				std::fprintf(file, ",%u", f.lifeWaiting);
				for (unsigned node = 0; node < kNeckNodes; ++node) {
					std::fprintf(file, ",%llu", static_cast<unsigned long long>(f.neckToken[node]));
					for (float value : f.neckRotation[node]) std::fprintf(file, ",%.9f", value);
				}
				const auto& r = f.rider;
				std::fprintf(file, ",%u,%u,%u,%u,%u,%u,%u,%u,%u,%.9f,%.9f,%.6f,%.6f,%.6f,%.6f",
					r.enabled, r.ownerEligible, r.updateCalled, r.eligible, r.updated, static_cast<unsigned>(r.apply), r.sway, r.attempts, r.beforeValid,
					r.pitch, r.roll, r.ax, r.ay, r.gain, r.miss);
				for (unsigned pass = 0; pass < 2; ++pass)
					for (unsigned node = 0; node < (pass ? kAdjustedNodes : kRiderNodes); ++node) {
						std::fprintf(file, ",%llu", static_cast<unsigned long long>(pass ? r.beforeToken[node] : r.token[node]));
						for (float value : pass ? r.before[node] : r.rotation[node]) std::fprintf(file, ",%.9f", value);
					}
				const auto& blend = f.headBlend;
				std::fprintf(file, ",%llu,%u,%u,%u,%u,%u,%.6f,%u,%u,%u,%u",
					static_cast<unsigned long long>(blend.token), blend.flags, blend.count, blend.captured,
					blend.high, blend.next, blend.threshold, blend.lookValid, blend.lookAllowed, blend.lookActive, blend.lookEnding);
				for (const auto& item : blend.items)
					std::fprintf(file, ",%llu,%u,%u,%u,%.6f,%.6f,%.6f,%.6f",
						static_cast<unsigned long long>(item.token), item.slot, item.owners, item.priority,
						item.weight, item.normalized, item.ease, item.time);
				const auto& s = f.steering;
				std::fprintf(file, ",%u,%u,%u,%u,%u,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f",
					s.captured, s.camera, s.viewSteer, s.freeLook, s.lookBack,
					s.headingBefore, s.headingAfter, s.steer, s.forward, s.reverse, s.brake, s.sweepYaw,
					s.keySteer, s.throttle, s.viewBefore, s.viewAfter, s.viewCone, s.lookHold,
					s.attack, s.release, s.turnCapacity, s.pivot, s.slopePitch, s.slopeRoll);
				const auto& m = f.motion;
				std::fprintf(file, ",%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%.6f,%.6f,%.6f",
					m.enabled, m.eligible, m.active, m.fading, m.busy, m.cancel, m.gait,
					m.currentClip, m.carryVerify, m.actionStopping, m.pendingAction,
					m.curve, m.velocity, m.deadZone);
				for (const Rein& rein : f.reins) {
					std::fprintf(file, ",%u", rein.applied);
					for (const Point& point : {rein.target, rein.grip, rein.guide, rein.bit}) WritePoint(file, point);
					for (float value : rein.gripRotate) std::fprintf(file, ",%.9f", value);
					for (const Point& point : rein.fingers) WritePoint(file, point);
					WritePoint(file, rein.hand);
					for (float value : rein.handRotate) std::fprintf(file, ",%.9f", value);
				}
				WritePoint(file, f.neck);
				WritePoint(file, f.head);
				std::fprintf(file, ",%.6f,%.6f,%.6f,%.6f,%.6f,%u,%u,%llu",
					f.intervalMs, f.updateMs, f.laneMs, f.blockerMs, f.cameraElapsed, f.cameraCalls, f.cameraFlags,
					static_cast<unsigned long long>(f.cameraToken));
				WritePoint(file, f.camera);
				for (float value : f.cameraRotation) std::fprintf(file, ",%.9f", value);
				std::fputc('\n', file);
			}
			saved = std::ferror(file) == 0;
			if (std::fclose(file) != 0) saved = false;
		}
		Log("horse anim trace: %s %s, %u rows, %u dropped (%s)",
			saved ? "saved" : "SAVE FAILED", s_path, s_count, s_dropped, reason);
		delete[] s_rows;
		s_rows = nullptr;
	}

	void Reset(const char* reason)
	{
		End(reason);
		s_attempted = false;
	}

	void Tick(bool wanted, bool playing, unsigned horse, float gameDt)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (!wanted || (s_attempted && horse != s_horse)) {
			Reset(wanted ? "horse changed" : "ride ended");
			if (!wanted) return;
		}
		auto now = Clock::now();
		if (!s_attempted) {
			s_attempted = true;
			s_horse = horse;
			s_count = s_dropped = s_nameOverflow = 0;
			s_names = 1;
			std::memset(s_lastClip, 0, sizeof(s_lastClip));
			s_rows = new (std::nothrow) Frame[kCapacity];
			if (!s_rows) {
				Log("horse anim trace: allocation failed for %u rows", kCapacity);
				return;
			}
			auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
				std::chrono::system_clock::now().time_since_epoch()).count();
			std::snprintf(s_path, sizeof(s_path), "drivables_horse_anim_%lld_%u.csv",
				static_cast<long long>(stamp), ++s_serial);
			s_start = s_previous = now;
			Log("horse anim trace: recording player on %08X, capacity %u, %s", horse, kCapacity, s_path);
		}
		if (!s_rows) return;
		Commit();
		if (s_count == kCapacity) {
			++s_dropped;
			return;
		}
		s_pending = {};
		s_pendingPass = s_pass;
		if (s_count) s_pending.intervalMs = std::chrono::duration<double, std::milli>(s_entry - s_lastEntry).count();
		s_lastEntry = s_entry;
		s_pending.frame = s_count;
		s_pending.playing = playing;
		s_pending.elapsed = std::chrono::duration<double>(now - s_start).count();
		s_pending.wallMs = std::chrono::duration<double, std::milli>(now - s_previous).count();
		s_pending.gameDt = gameDt;
		s_previous = now;
		s_hasPending = true;
	}
}
