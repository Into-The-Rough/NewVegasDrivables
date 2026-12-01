#pragma once

class Actor;
class BaseProcess;
class TESObjectREFR;
struct AnimData;

namespace Drivables::RideContinuation
{
	struct Token
	{
		const void* bank = nullptr;
		unsigned generation = 0;
		UInt32 vehicleID = 0;
		const TESObjectREFR* vehicle = nullptr;
		bool driving = false, active = false;
		UInt32 actorID = 0;
		const Actor* actor = nullptr;
		const BaseProcess* process = nullptr;
		const AnimData* animation = nullptr;
		bool firstPerson = false;
	};

	//omitted animation captures body data; first-person callers pass their own data
	Token Capture(Actor* actor = nullptr, AnimData* animation = nullptr,
		bool firstPerson = false);
	bool Current(const Token& token);

	struct PlayerToken
	{
		bool selected = false;
		unsigned generation = 0;
		UInt32 vehicleID = 0;
		const TESObjectREFR* vehicle = nullptr;
		bool driving = false, active = false;
	};

	PlayerToken CapturePlayer(TESObjectREFR* vehicle);
	bool CurrentPlayer(const PlayerToken& token);
}
