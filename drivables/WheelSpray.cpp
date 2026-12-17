#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameTasks.h"
#include "WheelSpray.h"
#include "UserSettings.h"
#include "RoadWetness.h"
#include "TempParticle.h"
#include "SceneApi.h"
#include "Log.h"
#include <cmath>

namespace Drivables::WheelSpray {
	constexpr const char* kSpray = "drivables\\effects\\wheel_spray.nif";
	constexpr unsigned kVehicles = 16;
	//the model emits for the first of these and the engine deletes it at the second
	constexpr float kJoinSeconds = 0.8f, kLifetime = 1.15f;
	constexpr float kMinSpeed = 4.0f, kMinSupport = 0.3f, kMinWetness = 0.05f;
	//game units: the sheet leaves the back of the contact patch, just clear of the road
	constexpr float kBehind = 18.0f, kLift = 4.0f;
	constexpr float kViewRange = 5000.0f;
	constexpr float kBudget = 10.0f, kPerSecond = 40.0f;

	struct Stream {
		UInt32 vehicle = 0;
		float next = 0;
	};

	static Stream s_streams[kVehicles];
	static unsigned s_next = 0;
	static float s_tokens = kBudget, s_clock = 0;
	static bool s_tried = false, s_ready = false;

	static Stream& Find(UInt32 vehicle)
	{
		for (Stream& stream : s_streams)
			if (stream.vehicle == vehicle) return stream;
		Stream& stream = s_streams[s_next];
		s_next = (s_next + 1) % kVehicles;
		stream = {vehicle, 0};
		return stream;
	}

	static bool Ready()
	{
		if (!s_tried) {
			s_tried = true;
			ModelLoader* loader = ModelLoader::GetSingleton();
			s_ready = loader && loader->LoadModel(kSpray, 0, true, false, false) != nullptr;
			if (!s_ready) Log("wheel spray: %s unavailable, no spray", kSpray);
		}
		return s_ready;
	}

	void Update(TESObjectREFR* vehicle, const Wheel* wheels, unsigned count, float heading, float speed, float dt)
	{
		if (UserSettings::PotatoMode()) return;
		float wet = RoadWetness::g_amount;
		float pace = std::fabs(speed);
		if (wet < kMinWetness || !vehicle || !vehicle->parentCell || vehicle->parentCell->IsInterior()) return;
		if (!std::isfinite(pace) || !std::isfinite(heading) || pace < kMinSpeed || !(dt > 0)) return;
		Stream& stream = Find(vehicle->refID);
		if (s_clock < stream.next) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		NiAVObject* body = (NiAVObject*)GetVehicleNode(vehicle);
		if (!pc || !body) return;
		float dx = vehicle->position.x - pc->position.x, dy = vehicle->position.y - pc->position.y;
		if (dx * dx + dy * dy > kViewRange * kViewRange || !Ready()) return;
		float sh = std::sin(heading), ch = std::cos(heading);
		//the model throws towards its own rear, which is the way the wheel came from
		float way = speed < 0 ? -1.0f : 1.0f;
		float scale = (std::min)(1.5f, 0.7f + pace / 40.0f) * (0.5f + 0.5f * wet);
		//x along the travel, z up
		TempParticle::Matrix rotation = {{{way * sh, -way * ch, 0}, {way * ch, way * sh, 0}, {0, 0, 1}}};
		for (unsigned i = 0; i < count && s_tokens >= 1; ++i) {
			const Wheel& wheel = wheels[i];
			if (wheel.support < kMinSupport || !std::isfinite(wheel.ground)) continue;
			float forward = wheel.forward - way * kBehind;
			TempParticle::Point at = {vehicle->position.x + sh * forward + ch * wheel.lateral,
				vehicle->position.y + ch * forward - sh * wheel.lateral, wheel.ground + kLift};
			s_tokens -= 1;
			//the next is timed from a stream that left a wheel, a hop or a spent budget tries again at once
			stream.next = s_clock + kJoinSeconds;
			//the effect follows the body so the stream leaves the wheel wherever the car has got to
			TempParticle::Spawn(vehicle->parentCell, kSpray, rotation, at, kLifetime, scale, body);
		}
	}

	void Tick(float dt)
	{
		if (!(dt > 0)) return;
		s_clock += dt;
		s_tokens = (std::min)(kBudget, s_tokens + dt * kPerSecond);
	}

	void Reset()
	{
		for (Stream& stream : s_streams) stream = {};
		s_next = 0;
		s_tokens = kBudget;
		s_clock = 0;
	}
}
