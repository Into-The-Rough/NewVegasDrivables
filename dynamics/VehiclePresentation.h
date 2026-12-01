#pragma once

#include <cstdint>

namespace VehiclePresentation {
	constexpr uint32_t kHighwayman = 0x000B03;
	constexpr uint32_t kSuperchargedHighwayman = 0x24BA75;

	constexpr uint32_t BaseLow(uint32_t low)
	{
		return low == kSuperchargedHighwayman ? kHighwayman : low;
	}
}
