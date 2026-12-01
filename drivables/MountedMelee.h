#pragma once

#include <cstdint>

class Actor;
class PlayerCharacter;
class TESObjectWEAP;

namespace Drivables::MountedMelee {
	enum class PoseState : uint8_t { Pending, Playing, Releasing, Released, Lost };

	struct PoseStatus {
		PoseState state = PoseState::Lost;
		uint32_t serial = 0, sequenceEpoch = 0;
		float elapsed = 0, duration = 0, strikeTime = 0;
	};

	struct PoseAdapter {
		bool (*request)(PlayerCharacter*, uint32_t serial, bool left, bool backward) = nullptr;
		PoseStatus (*read)(uint32_t serial) = nullptr;
		void (*release)(uint32_t serial) = nullptr;
	};

	struct Point {
		float x = 0, y = 0, z = 0;
	};

	struct Frame {
		PlayerCharacter* player = nullptr;
		Actor* mount = nullptr;
		TESObjectWEAP* weapon = nullptr;
		Point saddle;
		float aimX = 0, aimY = 1;
		float dt = 0, reachMult = 1.5f, coneDegrees = 45;
		bool eligible = false, paused = false, pressed = false, bufferEnabled = false;
	};

	void Update(const Frame& frame, const PoseAdapter& pose);
	bool Active();
	void Reset(const PoseAdapter& pose);
}
