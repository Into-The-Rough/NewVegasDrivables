#pragma once

#include <cstddef>

namespace RagdollSpring
{
	static_assert(sizeof(bhkSerializable) == 0x10);
	struct alignas(16) Cinfo
	{
		UInt32 base;
		hkpRigidBody* body;
		UInt32 pad[2];
		hkVector4 pivot;
		hkVector4 target;
		float damping, elasticity, maxAcceleration, objectDamping;
	};
	static_assert(sizeof(Cinfo) == 0x40);
	static_assert(offsetof(Cinfo, body) == 0x04);
	static_assert(offsetof(Cinfo, pivot) == 0x10);
	static_assert(offsetof(Cinfo, target) == 0x20);
	static_assert(offsetof(Cinfo, damping) == 0x30);
	static_assert(offsetof(Cinfo, elasticity) == 0x34);
	static_assert(offsetof(Cinfo, maxAcceleration) == 0x38);
	static_assert(offsetof(Cinfo, objectDamping) == 0x3C);

	struct ActionView
	{
		UInt8 prefix[0x08];
		hkpWorld* world;
		UInt8 pad[0x0C];
		hkpRigidBody* body;
	};
	static_assert(offsetof(ActionView, world) == 0x08);
	static_assert(offsetof(ActionView, body) == 0x18);
	static_assert(offsetof(ahkpWorld, world) == 0x350);
	static_assert(offsetof(bhkWorld, maybeFlags18) == 0x18);
	static_assert(offsetof(bhkWorld, unk1C) == 0x1C);

	inline void ToLocal(hkVector4& out, const hkpRigidBody* body, const hkVector4& point)
	{
		const auto& transform = body->motion.motionState.transform;
		out.SetPS(transform.rotation.MultiplyVector(point.PS() - transform.translation.PS()));
	}

	inline void ToWorld(hkVector4& out, const hkpRigidBody* body, const hkVector4& point)
	{
		ThisCall<void>(0xC7F640, &out, &body->motion.motionState.transform, &point);
	}

	inline hkpRigidBody* Body(bhkSerializable* spring)
	{
		auto action = spring ? (ActionView*)spring->refObject : nullptr;
		return action ? action->body : nullptr;
	}

	inline void Release(bhkSerializable* spring)
	{
		if (!spring) return;
		//bhkaction::remove uses its current world, including the native deferred-removal path
		spring->Unk_28();
		//the minimal build does not link jip's nireleaseobject translation unit
		if (InterlockedDecrement((LONG*)&spring->m_uiRefCount) == 0) spring->Free();
	}

	inline bhkWorld* WritableWorld(hkpRigidBody* body)
	{
		if (!body || !body->pWorld) return nullptr;
		auto world = ((ahkpWorld*)body->pWorld)->world;
		if (!world || world->refObject != body->pWorld) return nullptr;
		//a queued add has no action world yet, so remove cannot cancel it; admit only immediate adds
		if (world->maybeFlags18 || world->unk1C || body->pWorld->criticalOperationsLockCount) return nullptr;
		return world;
	}

	inline void PointVelocity(hkVector4& out, hkpRigidBody* body, const hkVector4& point)
	{
		//the sdk has no rigid-body point-velocity method; native code includes angular motion
		ThisCall<void>(0xCA0C40, body, &point, &out);
	}

	inline bool ApplyImpulse(hkpRigidBody* body, const hkVector4& impulse)
	{
		if (!WritableWorld(body)) return false;
		//the motion virtual alone omits wakeup; use the native rigid-body impulse operation
		ThisCall<void>(0x8182D0, body, &impulse);
		return true;
	}

	inline bhkSerializable* Create(hkpRigidBody* body, const hkVector4& pivot,
		const hkVector4& target, float acceleration)
	{
		auto world = WritableWorld(body);
		if (!world) return nullptr;
		Cinfo info;
		ThisCall<void>(0x4B4F40, &info);
		info.body = body;
		info.pivot = pivot;
		info.target = target;
		info.damping = 0.5f;
		info.elasticity = 0.3f;
		info.maxAcceleration = acceleration;
		info.objectDamping = 1.0f;
		//native bhk construction owns allocation, body references, and entity removal
		void* storage = CdeclCall<void*>(0xAA13E0, sizeof(bhkSerializable));
		if (!storage) return nullptr;
		auto spring = ThisCall<bhkSerializable*>(0x4B5040, storage, &info);
		InterlockedIncrement((LONG*)&spring->m_uiRefCount);
		if (!spring->SetWorld(world)) { Release(spring); return nullptr; }
		return spring;
	}

	inline void Move(bhkSerializable* spring, const hkVector4& target)
	{
		ThisCall<void>(0x8C5DF0, spring, &target);
	}
}
