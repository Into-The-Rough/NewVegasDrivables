#pragma once
#include <cstddef>
#include <cstdint>

struct hkCdBody;

namespace Drivables::SupportMeshWelding::Layout
{
	constexpr std::uint32_t kPackedContainerVtbl = 0x10C753C;
	constexpr std::uint32_t kTriangleKeyMask = 0xFFFFFF;
	constexpr int kIgnoreWinding = 0;
	constexpr std::uint8_t kTwoSided = 5, kNativeWelded = 0x10;

	struct Input {
		const hkCdBody* body[2];
	};
	struct Triangle {
		std::uint8_t prefix[0x14];
		std::uint16_t welding;
		std::uint8_t type;
	};
	struct Record {
		std::uint16_t vertex[3], welding;
	};
	struct Data {
		std::uint32_t vtable, references, count, vertices;
		std::uint8_t pad10[4];
		const Record* triangles;
	};
	struct Container {
		std::uint32_t vtable;
		std::uint8_t pad04[0x70];
		const Data* data;
	};
	struct Agent {
		std::uint8_t prefix[0x0B], flags;
	};
	static_assert(sizeof(void*) == 4);
	static_assert(offsetof(Input, body[1]) == 0x04);
	static_assert(offsetof(Triangle, welding) == 0x14);
	static_assert(offsetof(Triangle, type) == 0x16);
	static_assert(sizeof(Record) == 0x08);
	static_assert(offsetof(Record, welding) == 0x06);
	static_assert(offsetof(Data, count) == 0x08);
	static_assert(offsetof(Data, triangles) == 0x14);
	static_assert(offsetof(Container, data) == 0x74);
	static_assert(offsetof(Agent, flags) == 0x0B);
}
