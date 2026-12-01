#pragma once

struct NVSEInterface;
struct NVSECommandTableInterface;

namespace Drivables
{
	bool RegisterVehicleQueryCommands(const NVSEInterface* nvse);
	bool RegisterVehicleStateCommands(const NVSEInterface* nvse);
	bool RegisterHorseCommands(const NVSEInterface* nvse);
	void InitVehicleQueryPrimitives(NVSECommandTableInterface* commands);
}
