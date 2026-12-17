#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "CameraLookDiagnostics.h"
#include "DrivingCameraMotion.h"
#include "DrivingCameraClearance.h"
#include "ChaseOrbit.h"
#include "drivables/Config.h"
#include "drivables/RideApi.h"
#include "drivables/RideControls.h"
#include "drivables/MountInput.h"
#include "drivables/VehicleInteractionAccess.h"
#include "drivables/Log.h"
#include "drivables/HorseAnimTrace.h"
#include <chrono>
#include <cstdio>
#include <cstring>

namespace Drivables::CameraLookDiagnostics {
#if DRIVABLES_BUILD_MODE == 0
	using Clock = std::chrono::steady_clock;
	constexpr uint32_t kCapacity = 32768;

	enum Flags : uint32_t {
		Third = 1,
		RequestedThird = 2,
		Aim = 4,
		FixedWing = 8,
		PlaneLook = 16,
		Returning = 32,
		LookBack = 64,
		Stick = 128,
		Initialized = 256,
		Airborne = 512,
		Flight = 1024
	};

	static const char* const kStages[] = {
		"motion_before", "motion_after", "camera_before", "clearance_before", "clearance_after", "camera_after"};
	static const char* const kValues[] = {
		"drive_dt", "speed", "heading", "body_yaw", "body_pitch", "body_roll",
		"smooth_yaw", "smooth_pitch", "last_yaw", "last_pitch", "look_yaw", "look_pitch",
		"idle", "closing", "look_in", "look_applied", "roll", "distance", "clip_lift",
		"shake_x", "shake_z", "director_weight", "air_yaw", "vertical_lag",
		"player_x", "player_y", "player_z", "player_pitch", "player_roll", "player_yaw",
		"fov", "clearance_desired", "clearance_published", "clearance_fraction",
		"pad_right_x", "pad_right_y", "clearance_requested", "clearance_native",
		"hull_x", "hull_y", "hull_z", "frame_z", "pivot_in_x", "pivot_in_y", "pivot_in_z",
		"pivot_out_x", "pivot_out_y", "pivot_out_z", "orbit_z", "floor_lift"};

	struct Pose {
		float rotation[9] = {};
		float position[3] = {};
		float scale = 0;
	};

	struct Row {
		double elapsed = 0;
		uint32_t frame = 0, logic = 0, flags = 0, cameraFlags = 0;
		int32_t mouseX = 0, mouseY = 0;
		uintptr_t node = 0, parent = 0, live = 0;
		uint32_t clearanceStatus = 0, clearanceFrame = 0, clearanceOwner = 0, queries = 0;
		uint32_t hitRef = 0, nativeHitRef = 0, vatsMode = 0, actorSkips = 0;
		Stage stage = Stage::MotionBefore;
		float values[sizeof(kValues) / sizeof(*kValues)] = {};
		Pose local, world, rendered;
	};

	static Row s_rows[kCapacity];
	static uint32_t s_owner = 0, s_next = 0, s_count = 0, s_overwritten = 0, s_serial = 0, s_logic = 0;
	static bool s_enabled = false;
	static bool s_recording = false, s_fixedWing = false, s_planeLook = false, s_airborne = false, s_flight = false;
	static float s_motion[6] = {}, s_tuning[6] = {};
	static Clock::time_point s_start;

	static void CopyPose(Pose& to, const NiTransform& from)
	{
		std::memcpy(to.rotation, &from.rotate, sizeof(to.rotation));
		to.position[0] = from.translate.x;
		to.position[1] = from.translate.y;
		to.position[2] = from.translate.z;
		to.scale = from.scale;
	}

	static void Flush(const char* reason)
	{
		if (!s_count) return;
		char path[128];
		auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::system_clock::now().time_since_epoch())
						 .count();
		std::snprintf(path, sizeof(path), "drivables_camera_%lld_%u.csv", static_cast<long long>(stamp), ++s_serial);
		FILE* file = std::fopen(path, "w");
		if (!file) {
			Log("camera look trace: cannot write %s, retaining %u samples", path, s_count);
			return;
		}
		static char fileBuffer[65536];
		std::setvbuf(file, fileBuffer, _IOFBF, sizeof(fileBuffer));
		std::fprintf(file, "#camera_look_trace,5\n#build,%s %s\n#vehicle,%08X\n#reason,%s\n#overwritten,%u\n",
			__DATE__, __TIME__, s_owner, reason, s_overwritten);
		std::fprintf(file, "#tuning,delay,rate,max_rate_deg_s,yaw_follow,motion_mode,heading_follow\n#tuning");
		for (float value : s_tuning) std::fprintf(file, ",%.6f", value);
		std::fputs("\n#flags,1=third 2=requested_third 4=aim 8=fixed_wing 16=plane_look 32=returning 64=look_back 128=stick 256=initialized 512=airborne 1024=flight\n"
				   "#camera_flags,1=transition 2=shot 4=head_eye 8=clearance 16=vats 32=thermal 64=director 128=ride_transition 256=mount 512=loop 1024=flyby 2048=missile 4096=beam 8192=handoff\n"
				   "#clearance_status,1=clear 2=retracted 3=holding 8=start_blocked 10=fallback\n"
				   "elapsed_s,frame,logic,stage,flags,camera_flags,mouse_x,mouse_y,node,parent,live,clearance_status,clearance_frame,clearance_owner,queries,hit_ref,native_hit_ref,vats_mode,actor_skips",
			file);
		for (const char* name : kValues) std::fprintf(file, ",%s", name);
		for (const char* pose : {"local", "world", "rendered"}) {
			for (unsigned i = 0; i < 9; ++i) std::fprintf(file, ",%s_r%u", pose, i);
			std::fprintf(file, ",%s_x,%s_y,%s_z,%s_scale", pose, pose, pose, pose);
		}
		std::fputc('\n', file);
		for (uint32_t i = 0; i < s_count; ++i) {
			const Row& row = s_rows[(s_next + kCapacity - s_count + i) % kCapacity];
			std::fprintf(file, "%.9f,%u,%u,%s,%u,%u,%d,%d,%llX,%llX,%llX,%u,%u,%08X,%u,%08X,%08X,%u,%u",
				row.elapsed, row.frame, row.logic, kStages[static_cast<unsigned>(row.stage)], row.flags, row.cameraFlags,
				row.mouseX, row.mouseY, static_cast<unsigned long long>(row.node),
				static_cast<unsigned long long>(row.parent), static_cast<unsigned long long>(row.live),
				row.clearanceStatus, row.clearanceFrame, row.clearanceOwner, row.queries, row.hitRef, row.nativeHitRef, row.vatsMode, row.actorSkips);
			for (float value : row.values) std::fprintf(file, ",%.9g", value);
			for (const Pose* pose : {&row.local, &row.world, &row.rendered}) {
				for (float value : pose->rotation) std::fprintf(file, ",%.9g", value);
				for (float value : pose->position) std::fprintf(file, ",%.9g", value);
				std::fprintf(file, ",%.9g", pose->scale);
			}
			std::fputc('\n', file);
		}
		bool saved = !std::ferror(file);
		if (std::fclose(file) != 0) saved = false;
		Log("camera look trace: %s %s, vehicle %08X samples %u overwritten %u (%s)",
			saved ? "saved" : "write failed", path, s_owner, s_count, s_overwritten, reason);
		if (saved) s_next = s_count = s_overwritten = 0;
	}

	void SetEnabled(bool enabled)
	{
		if (enabled == s_enabled) return;
		s_enabled = enabled;
		//what was gathered so far is dropped, a trace switched off is not written
		s_recording = false;
		s_owner = s_next = s_count = s_overwritten = 0;
		Log("camera look trace: %s", enabled ? "on" : "off");
	}

	void Tick(uint32_t owner, bool paused)
	{
		if (!s_enabled) return;
		if (owner != s_owner) {
			Flush("ride changed");
			s_owner = owner;
			s_next = s_count = s_overwritten = s_logic = 0;
			std::memset(s_motion, 0, sizeof(s_motion));
			std::memset(s_tuning, 0, sizeof(s_tuning));
			s_fixedWing = s_planeLook = s_airborne = s_flight = false;
			s_start = Clock::now();
		}
		if (paused && s_recording) Flush("menu opened");
		s_recording = owner && !paused;
	}

	static const NiAVObject* LiveCamera()
	{
		SceneGraph* scene = *(SceneGraph**)0x11DEB7C;
		return scene ? scene->camera : nullptr;
	}

	void Camera(Stage stage, const NiAVObject* camera, uint32_t flags)
	{
		auto* horse = stage == Stage::CameraAfter ? HorseAnimTrace::Current(GetPlayerVehicle()) : nullptr;
		if (auto* live = horse ? LiveCamera() : nullptr) {
			horse->cameraToken = reinterpret_cast<uintptr_t>(live);
			const auto& pose = live->m_transformWorld;
			horse->camera = {pose.translate.x, pose.translate.y, pose.translate.z};
			std::memcpy(horse->cameraRotation, &pose.rotate, sizeof(horse->cameraRotation));
			HorseAnimTrace::RecordCamera(*horse, flags);
		}
		if (!s_recording || GetPlayerVehicle() != s_owner) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return;
		Row& row = s_rows[s_next];
		row = {};
		row.elapsed = std::chrono::duration<double>(Clock::now() - s_start).count();
		row.frame = DrivablesFrame();
		row.logic = s_logic;
		row.stage = stage;
		row.cameraFlags = flags;
		row.vatsMode = VATSCameraData::Get()->mode;
		row.actorSkips = DrivingCameraClearance::ActorSkips();
		const auto& state = DrivingCameraMotion::Read();
		OSInputGlobals* input = OSInputGlobals::GetSingleton();
		bool aim = input && (MountInput::MouseHeld(1) || (s_fixedWing && RideControls::Held(RideControls::Action::Aim)));
		row.flags = (pc->IsThirdPerson() ? Third : 0u) | (pc->byte64C ? RequestedThird : 0u)
			| (aim ? Aim : 0u) | (s_fixedWing ? FixedWing : 0u) | (s_planeLook ? PlaneLook : 0u)
			| (state.recentre.returning ? Returning : 0u) | (state.lookBack ? LookBack : 0u)
			| (state.recentre.stick ? Stick : 0u) | (state.initialized ? Initialized : 0u)
			| (s_airborne ? Airborne : 0u) | (s_flight ? Flight : 0u);
		row.mouseX = input ? input->currMouseMovementX : 0;
		row.mouseY = input ? input->currMouseMovementY : 0;
		const auto* pad = RideControls::RawPad();
		const auto& clearance = DrivingCameraClearance::Read();
		row.clearanceStatus = clearance.status;
		row.clearanceFrame = clearance.frame;
		row.clearanceOwner = clearance.owner;
		row.queries = clearance.queries;
		row.hitRef = clearance.hitRef;
		row.nativeHitRef = clearance.nativeHitRef;
		//the chase orbit's plan reads zero on a frame it did not reshape
		static const ChaseOrbit::Plan kNoPlan;
		const ChaseOrbit::Plan& plan = ChaseOrbit::LastPlan().frame == row.frame ? ChaseOrbit::LastPlan() : kNoPlan;
		const float values[] = {
			s_motion[0], s_motion[1], s_motion[2], s_motion[3], s_motion[4], s_motion[5],
			state.smoothYaw, state.smoothPitch, state.lastYaw, state.lastPitch, state.lookYaw, state.lookPitch,
			state.recentre.idle, state.recentre.closing, state.lookIn, state.lookApplied, state.roll, state.distance,
			state.clipLift, state.shakeX, state.shakeZ, state.director.weight, state.airYaw, state.verticalLag,
			pc->position.x, pc->position.y, pc->position.z, pc->rotation.x, pc->rotation.y, pc->rotation.z,
			pc->worldFOV, clearance.desired, clearance.published, clearance.fraction,
			pad ? pad->sThumbRX / 32768.0f : 0, pad ? pad->sThumbRY / 32768.0f : 0,
			clearance.requested, clearance.nativeDistance,
			plan.hull[0], plan.hull[1], plan.hull[2], plan.frameZ, plan.pivotIn[0], plan.pivotIn[1], plan.pivotIn[2],
			plan.pivotOut[0], plan.pivotOut[1], plan.pivotOut[2], plan.orbitZ, plan.floorLift};
		static_assert(sizeof(values) == sizeof(row.values));
		std::memcpy(row.values, values, sizeof(values));
		if (camera) {
			row.node = reinterpret_cast<uintptr_t>(camera);
			row.parent = reinterpret_cast<uintptr_t>(camera->m_parent);
			CopyPose(row.local, camera->m_transformLocal);
			CopyPose(row.world, camera->m_transformWorld);
		}
		if (auto* live = LiveCamera()) {
			row.live = reinterpret_cast<uintptr_t>(live);
			CopyPose(row.rendered, live->m_transformWorld);
		}
		s_next = (s_next + 1) % kCapacity;
		if (s_count < kCapacity) ++s_count;
		else ++s_overwritten;
	}

	void Motion(const Config& config, const DrivingCameraMotion::Frame& frame, bool after)
	{
		if (frame.aiDriving || frame.vehicleID != s_owner || !s_recording) return;
		if (!after) ++s_logic;
		s_motion[0] = frame.dt;
		s_motion[1] = frame.motion.speed;
		s_motion[2] = frame.motion.heading;
		s_motion[3] = frame.motion.yaw;
		s_motion[4] = frame.motion.pitch;
		s_motion[5] = frame.motion.roll;
		s_fixedWing = config.fixedWing != 0;
		s_planeLook = s_fixedWing && (RideControls::Held(RideControls::Action::Aim) || DrivingCameraMotion::LookHeld(config));
		s_airborne = frame.motion.airborne;
		s_flight = frame.motion.flight;
		s_tuning[0] = config.camRecentreDelay;
		s_tuning[1] = config.camRecentreRate;
		s_tuning[2] = config.camRecentreMaxRate;
		s_tuning[3] = config.camYawFollowRate;
		s_tuning[4] = static_cast<float>(config.cameraMotion);
		s_tuning[5] = static_cast<float>(config.camHeadingFollow);
		Camera(after ? Stage::MotionAfter : Stage::MotionBefore, nullptr);
	}

	void End()
	{
		Tick(0, true);
	}
#else
	static uint32_t s_owner = 0, s_count = 0;
	static bool s_recording = false;
	void SetEnabled(bool) {}
	void Tick(uint32_t, bool) {}
	void Camera(Stage, const NiAVObject*, uint32_t) {}
	void Motion(const Config&, const DrivingCameraMotion::Frame&, bool) {}
	void End() {}
#endif
}
