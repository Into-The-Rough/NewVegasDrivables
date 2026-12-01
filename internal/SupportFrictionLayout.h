#pragma once
#include <cstddef>
#include <cstdint>

namespace Drivables::SupportHullFriction::Layout
{
	struct Registers {
		std::uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax, flags;
	};
	struct SolverLocals {
		std::uint8_t pad[0x10];
		float tangent1;
		std::uint8_t pad14[0x1C];
		float tangent0OrSpin;
		std::uint8_t pad34[0x1C];
		float tangent0WithSpin;
	};
	static_assert(sizeof(Registers) == 0x24 && offsetof(Registers, esp) == 0x0C);
	static_assert(offsetof(SolverLocals, tangent1) == 0x10);
	static_assert(offsetof(SolverLocals, tangent0OrSpin) == 0x30);
	static_assert(offsetof(SolverLocals, tangent0WithSpin) == 0x50);
}
