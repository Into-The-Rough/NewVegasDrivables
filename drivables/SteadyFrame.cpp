#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/SteadyFrame.h"
#include "drivables/Config.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include "drivables/RideControls.h"
#include "drivables/SteadyRides.h"
#include "camera/DrivingCameraMotion.h"
#include "dynamics/SteadyFrameCore.h"
#include "src/BuildMode.h"
#include <cmath>
#include <cstring>

namespace Drivables {
	UInt32 DrivablesFrame();
}

namespace Drivables::SteadyFrame {
	using SteadyFrameCore::Vec;

	struct Trace {
		float seconds = 0;
		uint32_t frames = 0, riderFrames = 0, cameraFrames = 0;
		float deckRoll = 0, deckPitch = 0, deckYaw = 0, deckTiltMost = 0, riderTilt = 0, riderTiltMost = 0;
		float deckRise = 0, riderRise = 0, cameraRise = 0, cameraTurn = 0;
		bool primed = false, riderPrimed = false, cameraPrimed = false;
		Vec deckUp, riderUp, deck, rider, camera;
		float deckHeading = 0, cameraHeading = 0;
	};

	static SteadyFrameCore::State s_state;
	static SteadyFrameCore::Output s_out;
	static SteadyFrameCore::Track s_rootCameraHeight;
	static float s_rootZ = 0;
	static bool s_rootCameraValid = false;
	static uint32_t s_vehicle = 0, s_frame = 0, s_riderFrame = 0;
	static bool s_valid = false, s_riderOn = false, s_cameraOn = false;
	static float s_body[9];
	static Trace s_trace;
	static bool s_riderApplied = false, s_cameraApplied = false;
	static Vec s_appliedRiderUp, s_appliedRider, s_appliedCamera;

	static bool Fresh() { return s_valid && DrivablesFrame() - s_frame <= 1; }

	static Vec ToVec(const NiVector3& v) { return {v.x, v.y, v.z}; }

	static void ToArray(const NiMatrix33& m, float out[3][3])
	{
		for (int i = 0; i < 3; i++)
			for (int j = 0; j < 3; j++) out[i][j] = m.cr[i][j];
	}

	static void ToMatrix(const float m[3][3], NiMatrix33& out)
	{
		for (int i = 0; i < 3; i++)
			for (int j = 0; j < 3; j++) out.cr[i][j] = m[i][j];
	}

	static float Degrees(float radians) { return radians * 57.29578f; }

	static void Record(const SteadyFrameCore::Input& in, float dt)
	{
		Trace& t = s_trace;
		Vec up = SteadyFrameCore::Column(in.raw.rotation, 2);
		float heading = SteadyFrameCore::NoseHeading(in.raw.rotation, t.deckHeading);
		if (t.primed) {
			float tilt = SteadyFrameCore::Angle(up, t.deckUp);
			if (tilt > t.deckTiltMost) t.deckTiltMost = tilt;
			//the up's travel along the nose is pitch, along the side is roll
			Vec moved = SteadyFrameCore::Add(up, t.deckUp, -1);
			t.deckPitch += std::fabs(SteadyFrameCore::Dot(moved, SteadyFrameCore::Column(in.raw.rotation, 0)));
			t.deckRoll += std::fabs(SteadyFrameCore::Dot(moved, SteadyFrameCore::Column(in.raw.rotation, 1)));
			t.deckYaw += std::fabs(SteadyFrameCore::Wrap(heading - t.deckHeading));
			t.deckRise += std::fabs(in.raw.position.z - t.deck.z);
		}
		t.deckUp = up;
		t.deckHeading = heading;
		t.deck = in.raw.position;
		t.primed = true;
		if (s_riderApplied) {
			if (t.riderPrimed) {
				float tilt = SteadyFrameCore::Angle(s_appliedRiderUp, t.riderUp);
				t.riderTilt += tilt;
				if (tilt > t.riderTiltMost) t.riderTiltMost = tilt;
				t.riderRise += std::fabs(s_appliedRider.z - t.rider.z);
				t.riderFrames++;
			}
			t.riderUp = s_appliedRiderUp;
			t.rider = s_appliedRider;
			t.riderPrimed = true;
		}
		if (s_cameraApplied) {
			if (t.cameraPrimed) {
				t.cameraRise += std::fabs(s_appliedCamera.z - t.camera.z);
				t.cameraTurn += std::fabs(SteadyFrameCore::Wrap(s_out.heading - t.cameraHeading));
				t.cameraFrames++;
			}
			t.camera = s_appliedCamera;
			t.cameraHeading = s_out.heading;
			t.cameraPrimed = true;
		}
		s_riderApplied = s_cameraApplied = false;
		t.frames++;
		t.seconds += dt;
		if (t.seconds < 1.0f) return;
		Log("steady frame: %.2fs %u frames | deck roll %.1f pitch %.1f yaw %.1f deg, most tilt %.2f, rider tilt %.1f deg most %.2f over %u frames | deck rise %.1f units, rider %.1f, camera %.1f | camera heading %.1f deg over %u frames | rider %d camera %d",
			t.seconds, t.frames, Degrees(t.deckRoll), Degrees(t.deckPitch), Degrees(t.deckYaw), Degrees(t.deckTiltMost),
			Degrees(t.riderTilt), Degrees(t.riderTiltMost), t.riderFrames, t.deckRise, t.riderRise, t.cameraRise,
			Degrees(t.cameraTurn), t.cameraFrames, s_riderOn ? 1 : 0, s_cameraOn ? 1 : 0);
		Trace next;
		next.primed = t.primed;
		next.deckUp = t.deckUp;
		next.deck = t.deck;
		next.deckHeading = t.deckHeading;
		next.riderPrimed = t.riderPrimed;
		next.riderUp = t.riderUp;
		next.rider = t.rider;
		next.cameraPrimed = t.cameraPrimed;
		next.camera = t.camera;
		next.cameraHeading = t.cameraHeading;
		t = next;
	}

	void Update(const Config& config, TESObjectREFR* vehicle, float dt, float heading, float travelX, float travelY, bool airborne)
	{
		RideControls::Ride ride = RideControls::RideFor(config);
		//the steady rider frame is a standing or pedalling rider's, drawn on the ride
		s_riderOn = SteadyRides::On(config.steadyRider, config.steadyRiderRides, ride) && config.bicycle && config.riderViewModel;
		s_cameraOn = SteadyRides::On(config.steadyCamera, config.steadyCameraRides, ride);
		NiNode* root = vehicle && (s_riderOn || s_cameraOn) ? (NiNode*)GetVehicleNode(vehicle) : nullptr;
		if (!root) {
			s_valid = false;
			return;
		}
		if (vehicle->refID != s_vehicle || DrivablesFrame() - s_frame > 1) {
			s_state = SteadyFrameCore::State();
			s_rootCameraHeight = SteadyFrameCore::Track();
			s_rootCameraValid = false;
			s_trace = Trace();
			s_riderApplied = s_cameraApplied = false;
		}
		s_vehicle = vehicle->refID;
		s_frame = DrivablesFrame();
		//the rider is built on the control node, a hull without one is followed at its root
		auto* control = (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)((UInt8*)root, "RotControl");
		const NiTransform& raw = (control ? control : (NiAVObject*)root)->m_transformWorld;
		SteadyFrameCore::Input in;
		in.raw.position = ToVec(raw.translate);
		ToArray(raw.rotate, in.raw.rotation);
		in.heading = heading;
		//the planar motion carries metres a second, the frame works in game units
		in.travelX = travelX * 70.0f;
		in.travelY = travelY * 70.0f;
		in.airborne = airborne;
		in.dt = dt;
		s_valid = SteadyFrameCore::Step(s_state, in, s_out);
		if (s_valid) {
			//track root z directly so dynamic RotControl heave is never inverted into the camera offset
			float rootZ = root->m_transformWorld.translate.z;
			if (std::isfinite(rootZ)) {
				if (!s_rootCameraValid || s_out.snapped || !std::isfinite(s_rootZ)) {
					SteadyFrameCore::Reset(s_rootCameraHeight, rootZ);
					s_rootCameraValid = true;
				} else {
					int steps = (int)std::ceil(dt / SteadyFrameCore::kSubStep);
					float h = dt / steps;
					float freq = airborne ? SteadyFrameCore::kCameraAirHeightFrequency : SteadyFrameCore::kCameraHeightFrequency;
					float settle = 1.0f - std::exp(-h / SteadyFrameCore::kSettle);
					float dz = rootZ - s_rootZ;
					for (int i = 1; i <= steps; i++) {
						float z = s_rootZ + dz * ((float)i / steps);
						SteadyFrameCore::Advance(s_rootCameraHeight, z, freq, settle, h);
						SteadyFrameCore::Hold(s_rootCameraHeight, z, SteadyFrameCore::kCameraHeightReach);
					}
				}
				s_rootZ = rootZ;
			} else s_rootCameraValid = false;
		}
		if constexpr (Drivables::BuildMode::Developer)
			if (s_valid) Record(in, dt);
	}

	void Rider(NiVector3& position, NiMatrix33& rotation)
	{
		if (!s_riderOn || !Fresh()) return;
		float raw[3][3], steady[3][3];
		ToArray(rotation, raw);
		SteadyFrameCore::Multiply(s_out.lean, raw, steady);
		ToMatrix(steady, rotation);
		position.z += s_out.riderLift;
		s_riderFrame = DrivablesFrame();
		if constexpr (Drivables::BuildMode::Developer) {
			s_riderApplied = true;
			s_appliedRiderUp = SteadyFrameCore::Column(steady, 2);
			s_appliedRider = ToVec(position);
		}
	}

	float RiderLift() { return s_riderOn && Fresh() && s_riderFrame == DrivablesFrame() ? s_out.riderLift : 0; }

	bool Camera(uint32_t vehicleRefID, const NiVector3& position, const NiMatrix33& rotation, NiVector3& outPosition,
		NiMatrix33& outRotation)
	{
		if (!s_cameraOn || !Fresh() || !vehicleRefID || vehicleRefID != s_vehicle) return false;
		float raw[3][3], steady[3][3];
		ToArray(rotation, raw);
		SteadyFrameCore::Levelled(raw, s_out.heading, steady);
		ToMatrix(steady, outRotation);
		outPosition = position;
		outPosition.z += s_rootCameraValid && std::isfinite(s_rootZ) ? s_rootCameraHeight.settled - s_rootZ : s_out.cameraLift;
		if constexpr (Drivables::BuildMode::Developer) {
			s_cameraApplied = true;
			s_appliedCamera = ToVec(outPosition);
		}
		return true;
	}

	bool AnchorLift(float& lift)
	{
		if (!s_cameraOn || !Fresh()) return false;
		lift = s_out.cameraLift - RiderLift();
		return true;
	}

	bool CameraMotion(DrivingCameraMotion::Motion& motion)
	{
		if (!s_cameraOn || !Fresh()) return false;
		float h = s_out.heading, s = std::sin(h), c = std::cos(h);
		//rows first, the nose in column 0 and the left in column 1 as the hull's are
		float body[9] = {s, -c, 0, c, s, 0, 0, 0, 1};
		std::memcpy(s_body, body, sizeof(body));
		motion.body = s_body;
		motion.pitch = SteadyFrameCore::CameraPitch(motion.pitch);
		motion.ownAcceleration = 1.0f - SteadyFrameCore::RampLean(s_state.up.z);
		motion.roll = 0;
		motion.verticalVelocity = s_out.cameraRise / 70.0f;
		return true;
	}
}
