#pragma once

#include <cstddef>

namespace HavokContact
{
	struct Point { float position[4], normal[4]; };
	struct AddedEventPrefix {
		enum Type { kToi, kManifold };
		enum Status { kAccept, kReject };
		const hkCdBody* body[2];
		UInt32 type;
		hkpRigidBody* entity;
		const Point* point;
		const void* cache;
		void* properties;
		float separatingVelocity;
		UInt32 status;
	};
	struct Properties {
		UInt8 data[0x0F];
		UInt8 flags;
		static constexpr UInt8 kDisabled = 8;
	};
	struct Event {
		enum Type { kToi, kExpandManifold, kManifold };
		UInt32 source;
		hkpRigidBody* body[2];
		void* manager;
		UInt32 type;
		Point* point;
		Properties* properties;
		UInt8 fullManifold, first, last, pad;
		float* separatingVelocity;
		float* rotateNormal;
		void* shapeKeys;
		void* velocity[2];
	};
	struct EntityListeners {
		UInt8 prefix[0x200];
		void** data;
		UInt16 count, capacity;
	};
	static_assert(sizeof(Point) == 0x20);
	static_assert(offsetof(Point, normal) == 0x10);
	static_assert(sizeof(AddedEventPrefix) == 0x24);
	static_assert(offsetof(AddedEventPrefix, type) == 0x08);
	static_assert(offsetof(AddedEventPrefix, entity) == 0x0C);
	static_assert(offsetof(AddedEventPrefix, point) == 0x10);
	static_assert(offsetof(AddedEventPrefix, status) == 0x20);
	static_assert(offsetof(Properties, flags) == 0x0F);
	static_assert(sizeof(Event) == 0x34);
	static_assert(offsetof(Event, body) == 0x04);
	static_assert(offsetof(Event, type) == 0x10);
	static_assert(offsetof(Event, point) == 0x14);
	static_assert(offsetof(Event, properties) == 0x18);
	static_assert(offsetof(Event, separatingVelocity) == 0x20);
	static_assert(offsetof(EntityListeners, data) == 0x200);
	static_assert(offsetof(EntityListeners, count) == 0x204);
}
