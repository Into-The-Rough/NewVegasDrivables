#include "internal/prefix.h"
#include "SceneApi.h"
#include "VehicleProfiles.h"
#include "OneBody.h"
#include "MotorcycleMudguard.h"
#include "Log.h"
#include <cmath>
#include <cstdint>
#include <cstring>

namespace Drivables {
	static NiUpdateData s_niUpdateData;

	void UpdateSceneObject(uint8_t* object)
	{
		MotorcycleMudguard::Sync((NiAVObject*)object);
		if (object) ((NiAVObject*)object)->UpdateDownwardPass(s_niUpdateData, 0);
	}

	NiVector3 WorldDeltaToLocal(NiAVObject* parent, const NiVector3& delta)
	{
		//inverse-vector sdk helper is unlinked and groups products differently
		const NiMatrix33& m = parent->m_transformWorld.rotate;
		float scale = parent->m_transformWorld.scale;
		if (fabsf(scale) < 0.001f) scale = 1.0f;
		NiVector3 local = {
			(m.cr[0][0] * delta.x + m.cr[1][0] * delta.y + m.cr[2][0] * delta.z) / scale,
			(m.cr[0][1] * delta.x + m.cr[1][1] * delta.y + m.cr[2][1] * delta.z) / scale,
			(m.cr[0][2] * delta.x + m.cr[1][2] * delta.y + m.cr[2][2] * delta.z) / scale
		};
		return local;
	}

	uint8_t* GetVehicleNode(TESObjectREFR* veh)
	{
		if (!veh) return nullptr;
		if (OneBody::IsHull(veh->refID)) {
			return (uint8_t*)veh->GetRefNiNode();
		}
		if (veh->baseForm)
			if (Config* p = ProfileForForm(veh->baseForm->refID))
				if (p->oneBody) {
					uint32_t hullID = OneBody::HullFor(veh->refID);
					TESForm* f = hullID ? LookupForm(hullID) : nullptr;
					if (f && f->typeID == kFormType_TESObjectREFR)
						if (uint8_t* hnode = GetVehicleNode((TESObjectREFR*)f)) return hnode;
				}
		return (uint8_t*)veh->GetRefNiNode();
	}

	static void Mat3Mul(const float* a, const float* b, float* out)
	{
		//native x87 multiplication differs from the existing scalar path under ftz
		for (int r = 0; r < 3; r++)
			for (int c = 0; c < 3; c++)
				out[r * 3 + c] = a[r * 3] * b[c] + a[r * 3 + 1] * b[3 + c] + a[r * 3 + 2] * b[6 + c];
	}

	void ApplyChassisLeanImpl(TESObjectREFR* veh, float pitch, float roll, float zOff)
	{
		uint8_t* root = GetVehicleNode(veh);
		if (!root) return;
		uint8_t* node = SpliceNode(root, "Bip01", "##DrvLean");
		if (!node) return;
		uint8_t** kids = *(uint8_t***)(node + 0xA0);
		uint8_t* chassis = kids ? kids[0] : nullptr;
		if (!chassis) return;
		float cx = cosf(pitch), sx = sinf(pitch), cy = cosf(roll), sy = sinf(roll);
		float rx[9] = { 1, 0, 0, 0, cx, -sx, 0, sx, cx };
		float ry[9] = { cy, 0, sy, 0, 1, 0, -sy, 0, cy };
		float* m = (float*)(node + 0x34);
		Mat3Mul(rx, ry, m);
		float* q = (float*)(chassis + 0x58);
		float* t = (float*)(node + 0x58);
		t[0] = q[0] - (m[0] * q[0] + m[1] * q[1] + m[2] * q[2]);
		t[1] = q[1] - (m[3] * q[0] + m[4] * q[1] + m[5] * q[2]);
		t[2] = q[2] - (m[6] * q[0] + m[7] * q[1] + m[8] * q[2]) + zOff;
		UpdateSceneObject(node);
	}

	void AddWorldUpOffset(uint8_t* node, float offset)
	{
		if (!node) return;
		NiAVObject* object = (NiAVObject*)node;
		NiNode* parent = object->m_parent;
		if (!parent) return;
		NiVector3 up = { 0, 0, offset };
		NiVector3 local = WorldDeltaToLocal(parent, up);
		object->m_transformLocal.translate.x += local.x;
		object->m_transformLocal.translate.y += local.y;
		object->m_transformLocal.translate.z += local.z;
		UpdateSceneObject(node);
	}

	void SetNodeAxisRot(uint8_t* root, const char* name, int axis, float angle)
	{
		uint8_t* n = ((uint8_t*(__cdecl*)(uint8_t*, const char*))kAddr_GetObjectByName)(root, name);
		if (!n) return;
		float c = cosf(angle), s = sinf(angle);
		float* m = (float*)(n + 0x34);
		if (axis == 0) {
			m[0] = 1;
			m[1] = 0;
			m[2] = 0;
			m[3] = 0;
			m[4] = c;
			m[5] = -s;
			m[6] = 0;
			m[7] = s;
			m[8] = c;
		} else if (axis == 1) {
			m[0] = c;
			m[1] = 0;
			m[2] = s;
			m[3] = 0;
			m[4] = 1;
			m[5] = 0;
			m[6] = -s;
			m[7] = 0;
			m[8] = c;
		} else {
			m[0] = c;
			m[1] = -s;
			m[2] = 0;
			m[3] = s;
			m[4] = c;
			m[5] = 0;
			m[6] = 0;
			m[7] = 0;
			m[8] = 1;
		}
		UpdateSceneObject(n);
	}

	void SetNodeScale(uint8_t* root, const char* name, float scale)
	{
		uint8_t* n = ((uint8_t*(__cdecl*)(uint8_t*, const char*))kAddr_GetObjectByName)(root, name);
		if (!n) return;
		((NiAVObject*)n)->m_transformLocal.scale = scale;
		UpdateSceneObject(n);
	}

	static NiAVObject* FindNodeExact(NiAVObject* obj, const char* name)
	{
		if (!obj) return nullptr;
		NiNode* node = obj->GetNiNode();
		if (!node) return nullptr;
		const char* n = obj->GetName();
		if (n && !strcmp(n, name)) return obj;
		for (uint16_t i = 0; i < node->m_children.firstFreeEntry; i++)
			if (NiAVObject* r = FindNodeExact(node->m_children.data[i], name))
				return r;
		return nullptr;
	}

	uint8_t* FindWheelNode(uint8_t* root, const char* name)
	{
		NiAVObject* o = (NiAVObject*)((uint8_t*(__cdecl*)(uint8_t*, const char*))
			kAddr_GetObjectByName)(root, name);
		if (o && o->GetNiNode()) return (uint8_t*)o;
		//engine and jip lookups stop at the first matching shape; keep searching for a node
		NiAVObject* node = FindNodeExact((NiAVObject*)root, name);
		if (node && !o) Log("tyre: %s only found by node walk", name);
		return node ? (uint8_t*)node : (uint8_t*)o;
	}

	uint8_t* NodeLean(uint8_t* root, float pitch, float roll, float zOff,
		float fwdOff, float latOff)
	{
		uint8_t* n = ((uint8_t*(__cdecl*)(uint8_t*, const char*))kAddr_GetObjectByName)(root, "RotControl");
		if (n) {
			//rotcontrol is x-forward: roll is x, pitch is y, and positive y tips the nose down
			float cr = cosf(roll), sr = sinf(roll), cp2 = cosf(-pitch), sp2 = sinf(-pitch);
			float rx[9] = { 1, 0, 0, 0, cr, -sr, 0, sr, cr };
			float ry[9] = { cp2, 0, sp2, 0, 1, 0, -sp2, 0, cp2 };
			Mat3Mul(rx, ry, (float*)(n + 0x34));
			UpdateSceneObject(n);
		}
		uint8_t* base = ((uint8_t*(__cdecl*)(uint8_t*, const char*))kAddr_GetObjectByName)(root, "Base");
		if (base) {
			//supported rigs author base at zero; a cached live datum can preserve rollover lift
			((NiAVObject*)base)->m_transformLocal.translate = { fwdOff, latOff, zOff };
			UpdateSceneObject(base);
		}
		return n;
	}
}
