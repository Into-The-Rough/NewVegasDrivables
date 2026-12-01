#pragma once
#include <cstdint>

namespace Drivables::SupportHullFriction
{
	bool InitHooks();
	void Bind(std::uintptr_t body);
}
