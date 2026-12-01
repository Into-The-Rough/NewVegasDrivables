#pragma once
#include <cstdint>

namespace SupportImpulseDiagnostic { struct Frame; }

namespace Drivables::SupportImpulseDiagnostics
{
	bool InitHooks();
	void Reset();
	void Begin(unsigned frame, std::uintptr_t body, std::uintptr_t world,
		unsigned vehicle, unsigned proxy, SupportImpulseDiagnostic::Frame& out);
	void Report(unsigned vehicle, unsigned lossFrame, const SupportImpulseDiagnostic::Frame& worst);
}
