#pragma once

#include <cstdint>

namespace Drivables::VehicleAccessSavePolicy
{
	constexpr std::uint32_t kRecordType = 'DRVX';
	constexpr std::uint32_t kFaultSize = 128;
	constexpr std::uint32_t kMaxRecords = 4096;

	constexpr bool Matches(std::uint32_t version, std::uint32_t length, std::uint32_t count)
	{
		return (version == 1 || version == 2) && count <= kMaxRecords
			&& length == 4 + count * ((version == 1 ? 9 : 17) + kFaultSize);
	}
}
