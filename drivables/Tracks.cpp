#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/Tracks.h"
#include "drivables/TrackLowerRun.h"
#include "drivables/Config.h"
#include "drivables/Log.h"
#include "drivables/SceneApi.h"
#include "internal/class_vtbls.h"
#include <cmath>
#include <cstring>

namespace Drivables::Tracks
{
	constexpr unsigned kSlots = 6;
	constexpr unsigned kMaxLinks = 64;
	constexpr unsigned kMaxWheels = 16;
	constexpr float kTwoPi = 6.2831853f;

	struct Quat { float w, x, y, z; };

	struct Link
	{
		NiAVObject* node;
		Quat rest;
		NiVector3 restPos;
	};

	struct Wheel
	{
		NiAVObject* node;
		unsigned index;
		float radius;
		float angle;
	};

	struct Slot
	{
		UInt32 vehicle;
		UInt8* root;
		Link links[2][kMaxLinks];
		unsigned linkCount[2];
		float pitch[2];
		float phase[2];
		Wheel wheels[2][kMaxWheels];
		unsigned wheelCount[2];
		bool logged;
		bool runLogged;
	};

	static Slot s_slots[kSlots];
	static unsigned s_next;

	static Quat FromMatrix(const NiMatrix33& m)
	{
		Quat q;
		float trace = m.cr[0][0] + m.cr[1][1] + m.cr[2][2];
		if (trace > 0) {
			float s = sqrtf(trace + 1.0f) * 2.0f;
			q.w = 0.25f * s;
			q.x = (m.cr[2][1] - m.cr[1][2]) / s;
			q.y = (m.cr[0][2] - m.cr[2][0]) / s;
			q.z = (m.cr[1][0] - m.cr[0][1]) / s;
		}
		else if (m.cr[0][0] > m.cr[1][1] && m.cr[0][0] > m.cr[2][2]) {
			float s = sqrtf(1.0f + m.cr[0][0] - m.cr[1][1] - m.cr[2][2]) * 2.0f;
			q.w = (m.cr[2][1] - m.cr[1][2]) / s;
			q.x = 0.25f * s;
			q.y = (m.cr[0][1] + m.cr[1][0]) / s;
			q.z = (m.cr[0][2] + m.cr[2][0]) / s;
		}
		else if (m.cr[1][1] > m.cr[2][2]) {
			float s = sqrtf(1.0f + m.cr[1][1] - m.cr[0][0] - m.cr[2][2]) * 2.0f;
			q.w = (m.cr[0][2] - m.cr[2][0]) / s;
			q.x = (m.cr[0][1] + m.cr[1][0]) / s;
			q.y = 0.25f * s;
			q.z = (m.cr[1][2] + m.cr[2][1]) / s;
		}
		else {
			float s = sqrtf(1.0f + m.cr[2][2] - m.cr[0][0] - m.cr[1][1]) * 2.0f;
			q.w = (m.cr[1][0] - m.cr[0][1]) / s;
			q.x = (m.cr[0][2] + m.cr[2][0]) / s;
			q.y = (m.cr[1][2] + m.cr[2][1]) / s;
			q.z = 0.25f * s;
		}
		return q;
	}

	static void ToMatrix(const Quat& q, NiMatrix33& m)
	{
		float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
		float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
		float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
		m.cr[0][0] = 1.0f - 2.0f * (yy + zz); m.cr[0][1] = 2.0f * (xy - wz); m.cr[0][2] = 2.0f * (xz + wy);
		m.cr[1][0] = 2.0f * (xy + wz); m.cr[1][1] = 1.0f - 2.0f * (xx + zz); m.cr[1][2] = 2.0f * (yz - wx);
		m.cr[2][0] = 2.0f * (xz - wy); m.cr[2][1] = 2.0f * (yz + wx); m.cr[2][2] = 1.0f - 2.0f * (xx + yy);
	}

	static Quat Slerp(Quat a, const Quat& b, float t)
	{
		float dot = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
		if (dot < 0) { dot = -dot; a.w = -a.w; a.x = -a.x; a.y = -a.y; a.z = -a.z; }
		float ka, kb;
		if (dot > 0.9995f) { ka = 1.0f - t; kb = t; }
		else {
			float angle = acosf(dot), s = sinf(angle);
			ka = sinf((1.0f - t) * angle) / s;
			kb = sinf(t * angle) / s;
		}
		Quat q = { a.w * ka + b.w * kb, a.x * ka + b.x * kb, a.y * ka + b.y * kb, a.z * ka + b.z * kb };
		float l = sqrtf(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
		if (l > 1.0e-6f) { q.w /= l; q.x /= l; q.y /= l; q.z /= l; }
		return q;
	}

	static NiAVObject* Find(UInt8* root, const char* name)
	{
		return root ? (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))kAddr_GetObjectByName)(root, name) : nullptr;
	}

	//the spinning shapes hang rigid under their bones with model-space vertex data, so
	//the vertical extent of the geometry is the wheel diameter whatever the bone pose
	static float GeometryRadius(NiAVObject* bone)
	{
		NiNode* node = bone ? bone->GetNiNode() : nullptr;
		if (!node) return 0;
		float low = 0, high = 0;
		bool any = false;
		for (auto iter = node->m_children.Begin(); iter; ++iter) {
			NiGeometry* geometry = *iter ? (*iter)->GetNiGeometry() : nullptr;
			if (!geometry || !geometry->geometryData || !geometry->geometryData->vertices) continue;
			const NiGeometryData* data = geometry->geometryData;
			for (UInt16 i = 0; i < data->numVertices; i++) {
				float z = data->vertices[i].z;
				if (!any || z < low) low = z;
				if (!any || z > high) high = z;
				any = true;
			}
		}
		return any ? (high - low) * 0.5f : 0;
	}

	static void Bind(Slot& slot, UInt32 vehicle, UInt8* root)
	{
		slot.vehicle = vehicle;
		slot.root = root;
		slot.linkCount[0] = slot.linkCount[1] = 0;
		slot.wheelCount[0] = slot.wheelCount[1] = 0;
		slot.phase[0] = slot.phase[1] = 0;
		slot.pitch[0] = slot.pitch[1] = 0;
		char name[16];
		for (unsigned side = 0; side < 2; side++) {
			char letter = side ? 'R' : 'L';
			for (unsigned i = 0; i < kMaxLinks; i++) {
				sprintf_s(name, "Trk%c%02u", letter, i);
				NiAVObject* node = Find(root, name);
				if (!node) break;
				Link& link = slot.links[side][i];
				link.node = node;
				link.rest = FromMatrix(node->m_transformLocal.rotate);
				link.restPos = node->m_transformLocal.translate;
				slot.linkCount[side] = i + 1;
			}
			unsigned count = slot.linkCount[side];
			if (count >= 3) {
				float total = 0;
				for (unsigned i = 0; i < count; i++) {
					const NiVector3& a = slot.links[side][i].restPos;
					const NiVector3& b = slot.links[side][(i + 1) % count].restPos;
					float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
					total += sqrtf(dx * dx + dy * dy + dz * dz);
				}
				slot.pitch[side] = total / count;
			}
			for (unsigned i = 1; i <= kMaxWheels; i++) {
				sprintf_s(name, "TrkWhl%c%02u", letter, i);
				NiAVObject* node = Find(root, name);
				if (!node) break;
				float radius = GeometryRadius(node);
				if (radius < 1.0f) continue;
				Wheel& wheel = slot.wheels[side][slot.wheelCount[side]++];
				wheel.node = node;
				wheel.index = i;
				wheel.radius = radius;
				wheel.angle = 0;
			}
		}
		if (!slot.logged) {
			slot.logged = true;
			Log("tracks: %08X bound links %u/%u pitch %.2f/%.2f wheels %u/%u", vehicle,
				slot.linkCount[0], slot.linkCount[1], slot.pitch[0], slot.pitch[1],
				slot.wheelCount[0], slot.wheelCount[1]);
		}
	}

	static bool Matches(const Slot& slot, UInt8* root)
	{
		if (slot.root != root) return false;
		if (slot.linkCount[0]) return Find(root, "TrkL00") == slot.links[0][0].node;
		if (slot.linkCount[1]) return Find(root, "TrkR00") == slot.links[1][0].node;
		char name[16];
		for (unsigned side = 0; side < 2; side++) {
			if (!slot.wheelCount[side]) continue;
			sprintf_s(name, "TrkWhl%c%02u", side ? 'R' : 'L', slot.wheels[side][0].index);
			return Find(root, name) == slot.wheels[side][0].node;
		}
		return true;
	}

	static Slot& SlotFor(UInt32 vehicle, UInt8* root)
	{
		for (Slot& slot : s_slots) {
			if (slot.vehicle != vehicle) continue;
			//a rebuilt 3d can reuse the root address, any cached child answers for the whole tree
			if (!Matches(slot, root))
				Bind(slot, vehicle, root);
			return slot;
		}
		Slot& slot = s_slots[s_next++ % kSlots];
		slot.logged = slot.runLogged = false;
		Bind(slot, vehicle, root);
		return slot;
	}

	static void Pose(Slot& slot, unsigned side, float speed, float dt)
	{
		unsigned count = slot.linkCount[side];
		if (count >= 3 && slot.pitch[side] > 0.01f) {
			float phase = slot.phase[side] + speed * dt / slot.pitch[side];
			phase -= floorf(phase);
			slot.phase[side] = phase;
			for (unsigned i = 0; i < count; i++) {
				const Link& a = slot.links[side][i];
				const Link& b = slot.links[side][(i + 1) % count];
				if (!a.node) continue;
				ToMatrix(Slerp(a.rest, b.rest, phase), a.node->m_transformLocal.rotate);
				NiVector3& t = a.node->m_transformLocal.translate;
				t.x = a.restPos.x + (b.restPos.x - a.restPos.x) * phase;
				t.y = a.restPos.y + (b.restPos.y - a.restPos.y) * phase;
				t.z = a.restPos.z + (b.restPos.z - a.restPos.z) * phase;
				UpdateSceneObject((UInt8*)a.node);
			}
		}
		for (unsigned i = 0; i < slot.wheelCount[side]; i++) {
			Wheel& wheel = slot.wheels[side][i];
			wheel.angle += speed / wheel.radius * dt;
			while (wheel.angle > kTwoPi) wheel.angle -= kTwoPi;
			while (wheel.angle < -kTwoPi) wheel.angle += kTwoPi;
			float c = cosf(wheel.angle), s = sinf(wheel.angle);
			float* m = (float*)&wheel.node->m_transformLocal.rotate;
			m[0] = c; m[1] = 0; m[2] = s; m[3] = 0; m[4] = 1; m[5] = 0; m[6] = -s; m[7] = 0; m[8] = c;
			UpdateSceneObject((UInt8*)wheel.node);
		}
	}

	static bool Runs(const Slot& slot, const Config& config, BeltRun (&runs)[2])
	{
		static_assert(kMaxLinks <= TrackBelt::kMaxPoints);
		bool both = true;
		for (unsigned side = 0; side < 2; side++) {
			NiAVObject* nodes[kMaxLinks];
			NiVector3 rest[kMaxLinks];
			unsigned count = slot.linkCount[side];
			for (unsigned i = 0; i < count; i++) {
				nodes[i] = slot.links[side][i].node;
				rest[i] = slot.links[side][i].restPos;
			}
			both &= LowerRun(slot.root, config, nodes, rest, count, runs[side]);
		}
		return both;
	}

	static void LogBelts(const Slot& slot, const Config& config)
	{
		BeltRun runs[2];
		Runs(slot, config, runs);
		LogLowerRun(slot.vehicle, runs);
	}

	void Update(TESObjectREFR* vehicle, const Config& config, UInt8* root, const Motion& motion)
	{
		if (!vehicle || !root || !config.tracked || !std::isfinite(motion.forward)
			|| !std::isfinite(motion.yawRate) || !(motion.dt > 0)) return;
		Slot& slot = SlotFor(vehicle->refID, root);
		if (!slot.runLogged) {
			slot.runLogged = true;
			LogBelts(slot, config);
		}
		if (!slot.linkCount[0] && !slot.linkCount[1] && !slot.wheelCount[0] && !slot.wheelCount[1]) return;
		//the outer track runs faster in a turn, both belts share the hull's forward speed
		float halfTrack = config.dynamicsHalfTrack / 70.0f;
		float left = (motion.forward - motion.yawRate * halfTrack) * 70.0f;
		float right = (motion.forward + motion.yawRate * halfTrack) * 70.0f;
		Pose(slot, 0, left, motion.dt);
		Pose(slot, 1, right, motion.dt);
	}

	bool LowerRuns(TESObjectREFR* vehicle, const Config& config, UInt8* root, BeltRun (&runs)[2])
	{
		if (!vehicle || !root || !config.tracked) return false;
		return Runs(SlotFor(vehicle->refID, root), config, runs);
	}

	void Forget(UInt32 vehicleID)
	{
		for (Slot& slot : s_slots)
			if (slot.vehicle == vehicleID) slot = {};
	}

	void Reset()
	{
		for (Slot& slot : s_slots) slot = {};
		s_next = 0;
	}
	unsigned ClimbArc(TESObjectREFR* vehicle,NiAVObject* root,unsigned side,int direction,
		TrackClimb::Sample (&out)[TrackClimb::kSamples],TrackClimb::Vector& forward)
	{
		if (!vehicle || !root || side>1) return 0;
		auto& slot=SlotFor(vehicle->refID,(UInt8*)root);
		unsigned count=slot.linkCount[side];
		if (!count || !slot.links[side][0].node->m_parent) return 0;
		auto parent=slot.links[side][0].node->m_parent;
		TrackClimb::Vector loop[kMaxLinks];
		for (unsigned i=0;i<count;++i) {
			if (slot.links[side][i].node->m_parent!=parent) return 0;
			auto p=slot.links[side][i].restPos; loop[i]={p.x,p.y,p.z};
		}
		unsigned used=TrackClimb::Arc(loop,count,direction,out);
		//the sdk transform copy omits scale
		const auto& world=parent->m_transformWorld;
		if (!std::isfinite(world.scale) || world.scale<=0) return 0;
		auto rotate=[&](TrackClimb::Vector p) {
			NiVector3 v(world.rotate.MultiplyVector(_mm_set_ps(0,p.z,p.y,p.x)));
			return TrackClimb::Vector{v.x,v.y,v.z};
		};
		forward=rotate({(float)direction,0,0});
		if (!TrackClimb::Normalize(forward)) return 0;
		for (unsigned i=0;i<used;++i) {
			out[i].point=TrackClimb::Add({world.translate.x,world.translate.y,world.translate.z},rotate(out[i].point),world.scale);
			out[i].tangent=rotate(out[i].tangent); out[i].outward=rotate(out[i].outward);
			if (!BodyDent::Finite(out[i].point) || !TrackClimb::Normalize(out[i].tangent) || !TrackClimb::Normalize(out[i].outward)) return 0;
		}
		return used;
	}
}
