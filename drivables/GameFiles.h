#pragma once

#include <cstdint>
#include <vector>

namespace Drivables::GameFiles
{
	enum Archive : uint32_t
	{
		kMeshes = 0x1,
		kTextures = 0x2,
		kMenus = 0x4,
	};

	//uses engine override/archive precedence; returns complete decoded bytes or an empty output
	bool Read(const char* path, uint32_t archive, std::vector<uint8_t>& out);
}
