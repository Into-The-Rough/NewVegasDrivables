#pragma once

struct NVSEInterface;

namespace Drivables {
	//DrvSeatPlayer and DrvRecordRoute, opcodes 0x40EC and 0x40ED
	bool RegisterSeatCommands(const NVSEInterface* nvse);
}
