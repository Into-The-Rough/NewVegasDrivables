#pragma once

struct NVSEInterface;
struct NVSEEventManagerInterface;

namespace Drivables
{
	bool RegisterDrvCommands(const NVSEInterface* nvse);
	void DrvCommandsInitEvents(NVSEEventManagerInterface* ev);
	void DrvCommandsUpdate();
}
