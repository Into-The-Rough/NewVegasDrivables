#pragma once

namespace Drivables::HeapAllocationHistory {
	void Init(const char* gameDirectory);
	void Capture(unsigned heap, unsigned block, unsigned preceding, unsigned base, unsigned extent, const char* reason);
	void Flush();
}
