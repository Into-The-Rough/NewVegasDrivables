#pragma once
#include <cstdint>

class PlayerCharacter;
struct NVSESerializationInterface;
namespace Drivables { struct Config; }

namespace Drivables::DrivingFov
{
	struct State
	{
		float applied = 0, punch = 0;
		bool zoomOn = false;
		float savedZoom = 0, currentZoom = 0;
	};

	struct Motion
	{
		float dt, speed, acceleration, swingScale;
		bool aiDriving, weaponStowed, boosting;
	};

	const State& Read();
	//boom share that holds the ride's on-screen size while the speed field of view widens
	float DollyScale();
	void BeginRide(PlayerCharacter* player);
	void EndRide(PlayerCharacter* player);
	//holds the third-person fov on the world fov until the exit view settles, then returns the boarding value
	void HandBack(PlayerCharacter* player, float dt, bool viewSettling);
	void Update(PlayerCharacter* player, const Config& config, const Motion& motion);
	void WeaponImpulse();
	void EndZoom();
	constexpr uint32_t kRecordType = 'DFOV';
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, uint32_t version, uint32_t length);
	void ClearLoaded();
	void RestoreLoaded(bool succeeded);
}
