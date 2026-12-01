#include "dynamics/BicycleGroundFit.h"
#include "drivables/BicycleGroundDiagnostics.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <initializer_list>
using namespace BicycleGroundFit;
using UInt8 = uint8_t;
using UInt32 = uint32_t;

struct NiVector3 {
	float x = 0, y = 0, z = 0;
};

struct NiMatrix33 {
	float cr[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};

	void MultiplyMatrices(const NiMatrix33& other)
	{
		NiMatrix33 out;
		for (int r = 0; r < 3; ++r)
			for (int c = 0; c < 3; ++c) {
				out.cr[r][c] = 0;
				for (int k = 0; k < 3; ++k) out.cr[r][c] += cr[r][k] * other.cr[k][c];
			}
		*this = out;
	}
};

static NiVector3 RotateNative(const NiMatrix33& m, NiVector3 v)
{
	return {m.cr[0][0] * v.x + m.cr[0][1] * v.y + m.cr[0][2] * v.z,
		m.cr[1][0] * v.x + m.cr[1][1] * v.y + m.cr[1][2] * v.z,
		m.cr[2][0] * v.x + m.cr[2][1] * v.y + m.cr[2][2] * v.z};
}

struct NiTransform {
	NiMatrix33 rotate;
	NiVector3 translate;
	float scale = 1;

	void GetInverse(NiTransform& out)
	{
		out.scale = 1 / scale;
		for (int r = 0; r < 3; ++r)
			for (int c = 0; c < 3; ++c) out.rotate.cr[r][c] = rotate.cr[c][r];
		auto v = RotateNative(out.rotate, translate);
		out.translate = {-v.x / scale, -v.y / scale, -v.z / scale};
	}
};

struct NiAVObject {
	NiTransform m_transformWorld, m_transformLocal;
	NiAVObject* m_parent = nullptr;
};

struct Form {
	uint32_t refID = 0x2A000AE6;
};

struct TESObjectREFR {
	Form* baseForm;
};

namespace Drivables {
	struct Config {
		bool bicycle = true, motorcycle = false, oneBody = true;
		bool bicycleGroundFit = true;
	};

	struct SuspensionWheelVisualFrame {
		uint8_t* node[6] = {};
		bool hit[6] = {};
		float support[6] = {};
		int count = 4;
	};

	namespace WheelClearance {
		struct State {
			float visualGroundLift = 0, wheelClipLogCooldown = 0;
		};

		struct Scene {
			TESObjectREFR* vehicle;
			TESObjectREFR* ignore;
			uint8_t* root;
			uint32_t filterInfo, refID;
		};

		struct Motion {
			bool airborne = false, flight = false, rollover = false, rolloverActive = false, havokRollover = false;
		};
	}

	struct Session {
		bool passiveMotion = false;

		struct {
			float wheelieTime = 0;
		} cyclePresentation;
	};

	static Session s_playerSession, ai;
	static Session* s_cur = &s_playerSession;
	static int s_mountPhase = 0;
	static float s_jumpGrace = 0;
	static bool active = true, missing = false;
	static int queries = 0, updates = 0;
	static NiAVObject lean;

	uint32_t BuiltinVehicleLow(uint32_t id) { return id >> 24 == 0x2A ? id & 0xFFFFFF : 0; }

	bool HkActive() { return active; }

	bool WheelAxis(NiAVObject* node, float& x, float& y, float& z, float& scale)
	{
		x = node->m_transformWorld.rotate.cr[0][1];
		y = node->m_transformWorld.rotate.cr[1][1];
		z = node->m_transformWorld.rotate.cr[2][1];
		scale = node->m_transformWorld.scale;
		return true;
	}

	namespace PuncturedTyre {
		NiAVObject* Find(NiAVObject* wheel) { return wheel; }

		float HalfWidth(NiAVObject*) { return 2.4f; }
	}

	bool ProbeVisualWheelSupport(float x, float, float, uint32_t, float* ground, TESObjectREFR*, TESObjectREFR*, void*)
	{
		++queries;
		*ground = x > 0 ? 6 : 0;
		return !missing;
	}

	uint8_t* FindWheelNode(uint8_t*, const char*) { return (uint8_t*)&lean; }

	namespace BicycleGroundSurface {
		struct Probe {
			const WheelClearance::Scene& scene;
			explicit Probe(const WheelClearance::Scene& scene) : scene(scene) {}
			bool operator()(float x, float y, float z, float& height)
			{
				return ProbeVisualWheelSupport(x, y, z, scene.filterInfo, &height, scene.vehicle, scene.ignore, nullptr);
			}
			uint32_t Queries() const { return 0; }

			uint32_t FullPicks() const { return 0; }

			uint32_t TriangleReads() const { return 0; }

			uint32_t TriangleTests() const { return 0; }
			float Rise() const { return 0; }
			uint32_t Candidates() const { return 0; }
			bool Limited() const { return false; }
		};
	}

	NiVector3 WorldDeltaToLocal(NiAVObject* parent, const NiVector3& v)
	{
		NiTransform inverse;
		parent->m_transformWorld.GetInverse(inverse);
		auto out = RotateNative(inverse.rotate, v);
		return {out.x * inverse.scale, out.y * inverse.scale, out.z * inverse.scale};
	}

	void UpdateSceneObject(uint8_t* node)
	{
		++updates;
		auto* object = (NiAVObject*)node;
		object->m_transformWorld = object->m_transformLocal;
		auto& parent = object->m_parent->m_transformWorld;
		object->m_transformWorld.rotate = parent.rotate;
		object->m_transformWorld.rotate.MultiplyMatrices(object->m_transformLocal.rotate);
		auto position = RotateNative(parent.rotate, object->m_transformLocal.translate);
		object->m_transformWorld.translate = {parent.translate.x + position.x * parent.scale,
			parent.translate.y + position.y * parent.scale, parent.translate.z + position.z * parent.scale};
		object->m_transformWorld.scale *= parent.scale;
	}

	void Log(const char*, ...) {}
}

//PRODUCTION
int main()
{
	using namespace Drivables;
	NiAVObject parent, front, rear;
	lean.m_parent = &parent;
	front.m_transformWorld.translate = {43.029f, 0, 24.5f};
	rear.m_transformWorld.translate = {-43.029f, 0, 24.5f};
	front.m_transformLocal.translate.z = -26.1887f;
	rear.m_transformLocal.translate.z = 24.5f;
	const auto frontLocal = front.m_transformLocal;
	const auto rearLocal = rear.m_transformLocal;
	Config config;
	Form base;
	TESObjectREFR vehicle{&base};
	WheelClearance::Scene scene{&vehicle, nullptr, (uint8_t*)&parent, 0, 42};
	WheelClearance::Motion motion;
	WheelClearance::State state;
	SuspensionWheelVisualFrame wheels;
	wheels.node[0] = (uint8_t*)&front;
	wheels.node[2] = (uint8_t*)&rear;
	wheels.hit[0] = wheels.hit[2] = true;
	wheels.support[0] = wheels.support[2] = 1;
	float radius[6] = {24.5f, 24.5f, 24.5f, 24.5f, 24.5f, 24.5f};
	BicycleGroundDiagnostics::Result trace;
	auto call = [&]() {
		trace = {};
		return BicyclePresentation::Correct(state, config, scene, motion, wheels, radius, &trace);
	};
	config.bicycleGroundFit = false;
	assert(!call() && queries == 0 && updates == 0);
	config.bicycleGroundFit = true;
	s_mountPhase = 1;
	bool* excluded[] = {&motion.airborne, &motion.flight, &motion.rollover, &motion.rolloverActive, &motion.havokRollover,
		&config.motorcycle, &s_playerSession.passiveMotion};
	for (auto* flag : excluded) {
		*flag = true;
		assert(!call());
		*flag = false;
	}
	config.bicycle = false;
	assert(!call());
	config.bicycle = true;
	config.oneBody = false;
	assert(!call());
	config.oneBody = true;
	active = false;
	assert(!call());
	active = true;
	s_cur = &ai;
	assert(!call());
	s_cur = &s_playerSession;
	for (int phase : {2, 3, 4, 5, 6, 7, 8, 99}) {
		s_mountPhase = phase;
		assert(!call());
	}
	s_mountPhase = 0;
	s_jumpGrace = 1;
	assert(!call());
	s_jumpGrace = 0;
	s_playerSession.cyclePresentation.wheelieTime = 1;
	assert(!call());
	s_playerSession.cyclePresentation.wheelieTime = 0;
	wheels.support[0] = wheels.support[2] = 0;
	assert(!call());
	assert(!trace.solved && !std::strcmp(trace.stage, "support") && trace.wheel == 2);
	wheels.support[0] = wheels.support[2] = 1;
	assert(queries == 0 && updates == 0);
	missing = true;
	assert(!call() && updates == 0);
	assert(trace.solved && trace.fit.status == Fit::Status::Sample && !trace.applied);
	missing = false;
	for (float angle : {0.0f, 0.7f, 1.4f}) {
		parent.m_transformWorld.rotate.cr[0][0] = std::cos(angle);
		parent.m_transformWorld.rotate.cr[0][1] = -std::sin(angle);
		parent.m_transformWorld.rotate.cr[1][0] = std::sin(angle);
		parent.m_transformWorld.rotate.cr[1][1] = std::cos(angle);
		parent.m_transformWorld.scale = 1.3f;
		NiTransform inverse;
		parent.m_transformWorld.GetInverse(inverse);
		lean.m_transformLocal = inverse;
		UpdateSceneObject((uint8_t*)&lean);
		int before = updates;
		assert(call() && updates == before + 1);
		assert(trace.applied && trace.fit.status == Fit::Status::Applied && trace.fit.measured == 3 && trace.fit.predicted == 3);
		assert(lean.m_transformWorld.rotate.cr[2][0] > 0.06f);
		assert(lean.m_transformWorld.translate.z > 2.9f && lean.m_transformWorld.translate.z < 3.2f);
		assert(std::fabs(lean.m_transformWorld.scale - 1) < 0.0001f);
		assert(!std::memcmp(&frontLocal, &front.m_transformLocal, sizeof(frontLocal)));
		assert(!std::memcmp(&rearLocal, &rear.m_transformLocal, sizeof(rearLocal)));
	}
	std::puts("PASS production bicycle adapter: fleet/stunt/support gates, negative front local rest, rotated/scaled parents, single scene write, wheel locals unchanged");
}
