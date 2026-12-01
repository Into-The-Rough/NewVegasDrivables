#pragma once
#include <cstddef>
#include <cstdint>

class hkpRigidBody;

namespace Drivables::SupportImpulseDiagnostics::Layout
{
	constexpr std::uintptr_t kContactDataVtbl = 0x10CC934;
	struct Point { float position[4], normal[4]; };
	struct Atom {
		std::uint16_t type, size, count, capacity;
		std::uint8_t userDataA, userDataB, stride, pad[5];
		std::uint16_t flags, basis;
		float radius, frictionResults[6];
		const Point* Points() const { return reinterpret_cast<const Point*>(this + 1); }
		const std::uint8_t* Properties() const {
			return reinterpret_cast<const std::uint8_t*>(Points() + capacity);
		}
	};
	struct ContactData {
		std::uintptr_t vtable;
		std::uint8_t pad[0x24];
		const Atom* atom;
	};
	struct Constraint {
		std::uint8_t prefix[0x0C];
		const ContactData* data;
		std::uint32_t priority;
		const hkpRigidBody* body[2];
	};
	struct Header {
		std::uint8_t type, stride;
		std::uint16_t pad, accumulatorA, accumulatorB;
		const std::uint8_t* results;
		const Constraint* constraint;
	};
	struct Jump { std::uint32_t type; std::int32_t offset; };
	struct Chain { std::uint16_t type, count; std::int32_t size; };
	struct PoweredChain {
		std::uint32_t type;
		std::uint16_t count, pad;
		std::uint32_t states, unused, size;
	};
	struct Normal { float linear[4], angularA[4], angularB[4]; };
	struct Friction2 { Normal tangent[2]; float cross, limit; const float* results; float pad; };
	struct Friction3 {
		Normal tangent[2];
		float angularA[4], angularB[4], cross, limit, radius;
		const float* results;
	};
	static_assert(sizeof(void*) == 4);
	static_assert(sizeof(Point) == 0x20 && offsetof(Point, normal) == 0x10);
	static_assert(sizeof(Atom) == 0x30 && offsetof(Atom, count) == 0x04);
	static_assert(offsetof(Atom, capacity) == 0x06 && offsetof(Atom, stride) == 0x0A);
	static_assert(offsetof(Atom, frictionResults) == 0x18);
	static_assert(offsetof(ContactData, atom) == 0x28);
	static_assert(offsetof(Constraint, data) == 0x0C && offsetof(Constraint, body) == 0x14);
	static_assert(sizeof(Header) == 0x10 && offsetof(Header, results) == 0x08);
	static_assert(offsetof(Header, constraint) == 0x0C);
	static_assert(offsetof(Jump, offset) == 0x04 && offsetof(Chain, size) == 0x04);
	static_assert(offsetof(PoweredChain, size) == 0x10);
	static_assert(sizeof(Normal) == 0x30 && offsetof(Normal, angularA) == 0x10);
	static_assert(offsetof(Normal, angularB) == 0x20);
	static_assert(sizeof(Friction2) == 0x70 && offsetof(Friction2, results) == 0x68);
	static_assert(sizeof(Friction3) == 0x90 && offsetof(Friction3, results) == 0x8C);
}
