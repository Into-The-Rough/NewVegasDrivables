#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameTasks.h"
#include "nvse/GameUI.h"
#include "drivables/Log.h"
#include "drivables/MissileCamera.h"
#include "drivables/ShipWeapons.h"
#include "camera/MissileCameraPolicy.h"
#include "drivables/RideControls.h"
#include "drivables/Hints.h"
#include <cstdlib>

namespace MissileCamera
{
	constexpr const char* kRigPath = "vatscameras\\misslauncherfollow01.nif";
	constexpr UInt32 kCameraRTTI = 0x11F4A18;
	constexpr UInt32 kNiPointerAssign = 0x66B0D0;
	constexpr UInt32 kSetTimeMultiplier = 0xAA4DB0;
	constexpr UInt32 kTimeMultiplierCurrent = 0x11AC3A0;
	constexpr UInt32 kTimeMultiplierTarget = 0x11AC3A4;
	constexpr float kTimeTolerance = 0.0001f;
	constexpr float kRigDuration = 17.0f;
	static NiAVObject* s_rig = nullptr;
	static MissileCameraPolicy::State s_state;
	static ShipWeapons::Shot s_shot;
	static UInt32 s_sourceID = 0;
	static NiVector3 s_position{ 0, 0, 0 }, s_target{ 0, 0, 0 };
	static NiVector3 s_right{ 1, 0, 0 };
	static bool s_viewValid = false;
	static bool s_timeOwned = false;
	static float s_restoreTime = 1.0f;

	static bool Finite(const NiVector3& value)
	{
		return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
	}

	static bool LoadRig()
	{
		if (s_rig) return true;
		ModelLoader* loader = ModelLoader::GetSingleton();
		if (!loader) return false;
		NiNode* model = loader->LoadModel(kRigPath, 0, true, false, false);
		//clone owns the animation state; the model cache is shared with native vats
		NiAVObject* clone = model ? ThisCall<NiAVObject*>(0xA5D680, model) : nullptr;
		ThisCall(kNiPointerAssign, &s_rig, clone);
		ThisCall(0x45A5E0, loader, kRigPath);
		if (!s_rig) return false;
		NiNode* node = s_rig->GetNiNode();
		NiAVObject* camera = node && node->m_children.Size() ? node->m_children[0] : nullptr;
		if (!CdeclCall<NiCamera*>(0x653270, (const NiRTTI*)kCameraRTTI, camera)) {
			ThisCall(kNiPointerAssign, &s_rig, (NiAVObject*)nullptr);
			return false;
		}
		return true;
	}

	static bool Sample(const ShipWeapons::FlightTelemetry& shot)
	{
		if (!s_rig) return false;
		NiVector3 position{ shot.position.x, shot.position.y, shot.position.z };
		NiVector3 forward{ shot.direction.x, shot.direction.y, shot.direction.z };
		if (!Finite(position) || !Finite(forward)) return false;
		float length = std::sqrt(forward.x * forward.x + forward.y * forward.y + forward.z * forward.z);
		if (!std::isfinite(length) || length < 0.001f) return false;
		forward.x /= length;
		forward.y /= length;
		forward.z /= length;
		NiUpdateData update;
		update.timePassed = (std::min)(s_state.flightTime, kRigDuration);
		update.updateControllers = true;
		ThisCall(0xA59C60, s_rig, &update);
		const NiVector3 offset = s_rig->m_transformWorld.translate;
		if (!Finite(offset) || std::fabs(offset.x) > 1000 || std::fabs(offset.y) > 1000
			|| std::fabs(offset.z) > 1000) return false;
		//the chase frame follows velocity with a level horizon, independent of missile spin
		float flat = std::hypot(forward.x, forward.y);
		if (flat > 0.01f) s_right = { forward.y / flat, -forward.x / flat, 0 };
		NiVector3 up{ s_right.y * forward.z, -s_right.x * forward.z,
			s_right.x * forward.y - s_right.y * forward.x };
		s_position = { position.x + s_right.x * offset.x + forward.x * offset.y + up.x * offset.z,
			position.y + s_right.y * offset.x + forward.y * offset.y + up.y * offset.z,
			position.z + s_right.z * offset.x + forward.z * offset.y + up.z * offset.z };
		s_target = position;
		s_viewValid = Finite(s_position);
		return s_viewValid;
	}

	static bool OwnsTime()
	{
		return s_timeOwned
			&& std::fabs(*(float*)kTimeMultiplierCurrent - MissileCameraPolicy::kTimeMultiplier) < kTimeTolerance
			&& std::fabs(*(float*)kTimeMultiplierTarget - MissileCameraPolicy::kTimeMultiplier) < kTimeTolerance;
	}

	static void ReleaseTime(const char* reason)
	{
		if (!s_timeOwned) return;
		bool restore = OwnsTime() && !VATSCameraData::Get()->mode;
		s_timeOwned = false;
		if (restore) ThisCall<void>(kSetTimeMultiplier, TimeGlobal::Get(), s_restoreTime, (char)1);
		Log("missile camera: time %s (%s) current %.3f target %.3f", restore ? "restored" : "yielded",
			reason, *(float*)kTimeMultiplierCurrent, *(float*)kTimeMultiplierTarget);
	}

	static void BeginTime()
	{
		float current = *(float*)kTimeMultiplierCurrent, target = *(float*)kTimeMultiplierTarget;
		//borrowing another effect's slow clock could resurrect it after its own owner expires
		if (!std::isfinite(current) || !std::isfinite(target)
			|| std::fabs(current - 1.0f) >= kTimeTolerance || std::fabs(target - 1.0f) >= kTimeTolerance) {
			Log("missile camera: time unchanged current %.3f target %.3f", current, target);
			return;
		}
		s_restoreTime = target;
		s_timeOwned = true;
		ThisCall<void>(kSetTimeMultiplier, TimeGlobal::Get(), MissileCameraPolicy::kTimeMultiplier, (char)1);
		Log("missile camera: time %.2f", MissileCameraPolicy::kTimeMultiplier);
	}

	static bool Start(ShipWeapons::Shot selected)
	{
		ShipWeapons::FlightTelemetry shot;
		if (!ShipWeapons::Telemetry(s_sourceID, shot, selected) || !shot.active) return false;
		MissileCameraPolicy::Start(s_state);
		s_shot = shot.shot;
		if (!Sample(shot)) {
			Reset("invalid-rig");
			return false;
		}
		BeginTime();
		Log("missile camera: follow %08X:%u hull %08X rig %s", s_shot.refID,
			s_shot.serial, s_sourceID, kRigPath);
		return true;
	}

	void Reset(const char* reason)
	{
		ReleaseTime(reason ? reason : "reset");
		bool hadState = s_state.phase != MissileCameraPolicy::kOff || s_rig;
		s_state = {};
		s_shot = {};
		s_sourceID = 0;
		s_viewValid = false;
		s_right = { 1, 0, 0 };
		ThisCall(kNiPointerAssign, &s_rig, (NiAVObject*)nullptr);
		if (hadState) Log("missile camera: reset %s", reason ? reason : "unspecified");
	}

	void OnLaunch(UInt32 sourceID, ShipWeapons::Shot shot, float chance)
	{
		if (!sourceID || !shot.refID || !shot.serial || s_state.phase != MissileCameraPolicy::kOff
			|| !std::isfinite(chance) || chance <= 0 || VATSCameraData::Get()->mode) return;
		float roll = chance >= 1 ? 0 : std::rand() / (RAND_MAX + 1.0f);
		bool selected = MissileCameraPolicy::Select(s_state, chance, roll);
		Log("missile camera: launch %08X:%u chance %.0f%% roll %.4f selected %u",
			shot.refID, shot.serial, chance * 100, roll, selected ? 1u : 0u);
		if (!selected) return;
		s_sourceID = sourceID;
		if (!LoadRig() || !Start(shot)) Reset("launch-unavailable");
	}

	void Update(UInt32 sourceID, float dt, bool allowed)
	{
		if (s_state.phase == MissileCameraPolicy::kOff) return;
		if (!allowed || !sourceID || sourceID != s_sourceID || VATSCameraData::Get()->mode
			|| !std::isfinite(dt) || dt <= 0 || dt > 0.2f) {
			Reset("ownership-lost");
			return;
		}
		//native timer +0x10 is unscaled delta despite the sdk's lastSecondsPassed name
		float realDt = TimeGlobal::Get()->lastSecondsPassed;
		if (!std::isfinite(realDt) || realDt <= 0 || realDt > 0.2f || (s_timeOwned && !OwnsTime())) {
			Reset("clock-changed");
			return;
		}
		ShipWeapons::FlightTelemetry shot;
		bool found = s_state.phase == MissileCameraPolicy::kFollow
			&& ShipWeapons::Telemetry(s_sourceID, shot, s_shot);
		bool live = found && shot.active;
		if ((live || (found && shot.impacted)) && !Sample(shot) && live) {
			Reset("invalid-pose");
			return;
		}
		MissileCameraPolicy::Phase previous = s_state.phase;
		//the jump control hands the view back at any point of the flight
		if (s_state.phase == MissileCameraPolicy::kFollow && Drivables::RideControls::Held(Drivables::RideControls::Action::Jump)) {
			MissileCameraPolicy::Return(s_state);
			Drivables::Hints::Used("air.misscam");
		}
		MissileCameraPolicy::Step(s_state, realDt, live, found && shot.impacted);
		if (s_state.phase != MissileCameraPolicy::kFollow && s_state.phase != MissileCameraPolicy::kImpact)
			ReleaseTime("return");
		if (s_state.phase != previous)
			Log("missile camera: phase %u -> %u shot %08X:%u impact %u", previous,
				s_state.phase, s_shot.refID, s_shot.serial, found && shot.impacted);
		if (s_state.phase == MissileCameraPolicy::kOff) Reset("complete");
	}

	bool Active()
	{
		return s_viewValid && s_state.phase >= MissileCameraPolicy::kFollow;
	}

	bool View(NiVector3& position, NiVector3& target, float& blend)
	{
		if (!Active()) return false;
		position = s_position;
		target = s_target;
		blend = s_state.weight;
		return true;
	}
}
