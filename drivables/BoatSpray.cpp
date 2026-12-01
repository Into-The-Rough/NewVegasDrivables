#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "BoatSpray.h"
#include "TempParticle.h"
#include "Log.h"
#include <cmath>

namespace Drivables::BoatSpray {
	constexpr const char* kSpray = "drivables\\effects\\wheel_spray.nif";
	constexpr unsigned kVehicles = 4;
	//the model emits for the first of these and the engine deletes it at the second
	constexpr float kJoinSeconds = 0.8f, kLifetime = 1.15f;
	constexpr float kMinSpeed = 3.0f, kMinThrottle = 0.25f, kLift = 4.0f, kViewRange = 5000.0f;
	//hull units: the skirt's shoulders either side, and the water under the fan's blast
	constexpr float kSkirt[4][2] = {{120, 100}, {120, -100}, {-60, 104}, {-60, -104}};
	constexpr float kFan[2] = {-235, 0};

	struct Stream {
		UInt32 vehicle = 0;
		float clock = 0, skirt = 0, fan = 0;
	};

	static Stream s_streams[kVehicles];
	static unsigned s_next = 0;
	static bool s_tried = false, s_ready = false;

	static Stream& Find(UInt32 vehicle)
	{
		for (Stream& stream : s_streams)
			if (stream.vehicle == vehicle) return stream;
		Stream& stream = s_streams[s_next];
		s_next = (s_next + 1) % kVehicles;
		stream = {vehicle};
		return stream;
	}

	static bool Ready()
	{
		if (!s_tried) {
			s_tried = true;
			ModelLoader* loader = ModelLoader::GetSingleton();
			s_ready = loader && loader->LoadModel(kSpray, 0, true, false, false) != nullptr;
			if (!s_ready) Log("boat spray: %s unavailable, no spray", kSpray);
		}
		return s_ready;
	}

	//the model throws towards its own rear, so it is turned to face the way the spray runs from
	static TempParticle::Matrix Facing(float x, float y)
	{
		return {{{x, -y, 0}, {y, x, 0}, {0, 0, 1}}};
	}

	static bool Spawn(TESObjectREFR* vehicle, NiAVObject* follow, const Hull& hull, WaterAt water,
		const float (&at)[2], const TempParticle::Matrix& rotation, float scale)
	{
		float x = hull.x + hull.forwardX * at[0] + hull.leftX * at[1];
		float y = hull.y + hull.forwardY * at[0] + hull.leftY * at[1];
		float height = 0;
		if (!water(vehicle, x, y, height)) return false;
		return TempParticle::Spawn(vehicle->parentCell, kSpray, rotation, {x, y, height + kLift}, kLifetime, scale, follow);
	}

	void Emit(TESObjectREFR* vehicle, NiAVObject* follow, const Hull& hull, WaterAt water, float dt)
	{
		if (!vehicle || !vehicle->parentCell || vehicle->parentCell->IsInterior() || !water
			|| !(hull.scale > 0) || !(dt > 0) || !std::isfinite(dt) || !std::isfinite(hull.throttle)
			|| !std::isfinite(hull.velocityX) || !std::isfinite(hull.velocityY)) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		float dx = hull.x - (pc ? pc->position.x : hull.x), dy = hull.y - (pc ? pc->position.y : hull.y);
		if (!pc || dx * dx + dy * dy > kViewRange * kViewRange) return;
		Stream& stream = Find(vehicle->refID);
		stream.clock += dt;
		float pace = std::sqrt(hull.velocityX * hull.velocityX + hull.velocityY * hull.velocityY);
		if (pace >= kMinSpeed && stream.clock >= stream.skirt && Ready()) {
			//the skirt sheds along the way the hull is moving, sideways in a slide
			auto rotation = Facing(hull.velocityX / pace, hull.velocityY / pace);
			float scale = hull.scale * (std::fmin)(1.6f, 0.8f + pace / 20.0f);
			bool shed = false;
			for (const auto& at : kSkirt) shed |= Spawn(vehicle, follow, hull, water, at, rotation, scale);
			//the next is timed from spray that reached the water, a dry skirt tries again at once
			if (shed) stream.skirt = stream.clock + kJoinSeconds;
		}
		float push = std::fabs(hull.throttle);
		if (push >= kMinThrottle && stream.clock >= stream.fan && Ready()) {
			//forward thrust blows the water astern, reverse blows it ahead
			float way = hull.throttle < 0 ? -1.0f : 1.0f;
			if (Spawn(vehicle, follow, hull, water, kFan, Facing(way * hull.forwardX, way * hull.forwardY), hull.scale * (0.6f + 0.8f * push)))
				stream.fan = stream.clock + kJoinSeconds;
		}
	}
}
