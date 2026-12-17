#pragma once

class Actor;
class PlayerCharacter;
class TESObjectREFR;
struct NiVector3;

namespace LivingMount {
	struct Input;
}

namespace Drivables::HorseBoarding {
	enum class Move {
		Ordinary,
		Shoulder,
		Alongside,
		Checking,
		Jog,
		Walk,
		Hop,
		Quick,
		Cancelled
	};
	constexpr float kShoulderSeconds = 40.f / 30.f;
	constexpr float kJogSeconds = 34.f / 30.f;
	constexpr float kPlantSpeed = 85.f;
	constexpr float kExitClockGrace = 1.f;

	constexpr float kWalkSeconds = 84.f / 24.f;
	constexpr float kHopSeconds = 64.f / 30.f;
	constexpr float kQuickSeconds = 49.f / 30.f;

	inline float Seconds(Move move)
	{
		switch (move) {
			case Move::Shoulder:
			case Move::Alongside: return kShoulderSeconds;
			case Move::Jog: return kJogSeconds;
			case Move::Walk: return kWalkSeconds;
			case Move::Hop: return kHopSeconds;
			case Move::Quick: return kQuickSeconds;
			default: return 0;
		}
	}

	inline bool AuthoredExit(Move move)
	{
		return move == Move::Jog || move == Move::Quick;
	}

	Move Current(unsigned id);
	void Reset();
	bool Shoulder(PlayerCharacter* player, TESObjectREFR* horse, bool right, const NiVector3& ordinary, float yaw);
	bool CheckDismount(TESObjectREFR* vehicle, bool right, bool starting, float dt);
	float ExitSpeed(unsigned id);
	enum class ClipEnd {
		Playing,
		Landed,
		Ordinary
	};
	ClipEnd AdvanceExit(unsigned id, float phase, float duration, float dt, float& cameraPhase);
	void ExitPoint(Move move, bool right, float yaw, NiVector3& feet);
	void Drive(unsigned id, int step, LivingMount::Input& command, bool exiting);
	NiVector3 ReleaseVelocity(Actor* horse);
}
