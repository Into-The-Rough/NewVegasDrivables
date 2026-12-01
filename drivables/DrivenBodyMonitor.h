#pragma once
#include <cstdint>

class TESObjectREFR;
class PlayerCharacter;
struct NiVector3;
namespace FlightPlanner { enum Mode : std::uint8_t; }

namespace Drivables::DrivenBodyMonitor
{
	struct Body
	{
		const UInt32& vehicleID;
		UInt8* const& cached;
		const UInt32* missedPackageSlots;
	};

	struct FlightStatus
	{
		const float& supportGap;
		const float& holdHeight;
		const FlightPlanner::Mode& mode;
		const bool& commandValid;
		const UInt32& rigidFlight;
	};

	struct CameraPose
	{
		const bool& valid;
		const NiVector3& world;
	};

	void Update(TESObjectREFR* vehicle, PlayerCharacter* player, float dt,
		const Body& body, const FlightStatus& flight, const CameraPose& camera);
}
