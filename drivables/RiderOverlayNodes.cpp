#ifndef RIDER_OVERLAY_NODES_TEST
#include "nvse/GameForms.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#endif
#include "drivables/RiderOverlayNodes.h"
#include <cmath>

namespace Drivables::RiderOverlayNodes {
	struct Entry {
		const char* name;
		bool clearTranslate;
	};

	//nv compatibility skeleton and 3rd person procedural movement overlay nodes below Bip01 NonAccum
	//HHRoot translation is kept intact so high-heels offsets survive
	static constexpr Entry kEntries[] = {
		{"360Corr0", true},
		{"360Corr1", false},
		{"360Corr2", false},
		{"RootControl", false},
		{"360Corr0Inrt", true},
		{"HHRoot", false},
		{"PelCont", false},
		{"Spn0Cont", false},
		{"Spn0ContInrt", false},
		{"Spn1Cont", false},
		{"Spn1ContInrt", false},
		{"Spn2Cont", false},
		{"Spn2ContInrt", false},
		{"PlayerSpineTracking", false},
		{"Neck0Cont", false},
		{"Neck1Cont", false},
		{"Neck1ContInrt", false},
		{"HeadCont", false},
		{"PlayerHeadTracking", false},
	};
	static constexpr UInt32 kCount = sizeof(kEntries) / sizeof(kEntries[0]);
	static_assert(kCount < 32);

	//3rd person procedural movement camera overlay nodes spliced above Camera3rd
	static constexpr Entry kCameraEntries[] = {
		{"CamContBob", true},
		{"CamContInt", true},
		{"CamContZ", true},
	};
	static constexpr UInt32 kCameraCount = sizeof(kCameraEntries) / sizeof(kCameraEntries[0]);
	static_assert(kCameraCount == kCameraNodeCount);

	static bool IsIdentityRotate(const NiMatrix33& m)
	{
		return m.cr[0][0] == 1.0f && m.cr[0][1] == 0.0f && m.cr[0][2] == 0.0f
			&& m.cr[1][0] == 0.0f && m.cr[1][1] == 1.0f && m.cr[1][2] == 0.0f
			&& m.cr[2][0] == 0.0f && m.cr[2][1] == 0.0f && m.cr[2][2] == 1.0f;
	}

	static bool NeutralizeNode(NiNode* node, bool clearTranslate)
	{
		bool dirty = false;
		NiVector3& tr = node->m_transformLocal.translate;
		if (clearTranslate
				? (tr.x != 0.0f || tr.y != 0.0f || tr.z != 0.0f)
				: (!std::isfinite(tr.x) || !std::isfinite(tr.y) || !std::isfinite(tr.z))) {
			tr = {0, 0, 0};
			dirty = true;
		}
		if (!IsIdentityRotate(node->m_transformLocal.rotate)) {
			node->m_transformLocal.rotate = NiMatrix33(1, 0, 0, 0, 1, 0, 0, 0, 1);
			dirty = true;
		}
		if (!std::isfinite(node->m_transformLocal.scale)) {
			node->m_transformLocal.scale = 1.0f;
			dirty = true;
		}
		return dirty;
	}

	static void Walk(NiAVObject* object, const char* const* keys, UInt32& remaining, UInt32& cleared, const char*& first)
	{
		NiNode* node = object ? object->GetNiNode() : nullptr;
		if (!node) return;
		if (const char* name = node->GetName()) {
			for (UInt32 i = 0; i < kCount; ++i) {
				UInt32 bit = 1u << i;
				if (!(remaining & bit) || keys[i] != name) continue;
				remaining &= ~bit;
				if (NeutralizeNode(node, kEntries[i].clearTranslate)) {
					if (!first) first = kEntries[i].name;
					++cleared;
				}
				break;
			}
		}
		if (!remaining) return;
		NiAVObject** kids = node->m_children.data;
		UInt16 end = node->m_children.Size();
		for (UInt16 i = 0; kids && i < end && remaining; ++i)
			if (kids[i]) Walk(kids[i], keys, remaining, cleared, first);
	}

	static void WalkCamera(NiAVObject* object, const char* const* keys, UInt32& remaining, UInt32& cleared,
		const char*& first, bool ancestorDirty, NiNode** dirtyRoots, UInt32 maxDirtyRoots, UInt32& dirtyCount)
	{
		NiNode* node = object ? object->GetNiNode() : nullptr;
		if (!node) return;
		if (const char* name = node->GetName()) {
			for (UInt32 i = 0; i < kCameraCount; ++i) {
				UInt32 bit = 1u << i;
				if (!(remaining & bit) || keys[i] != name) continue;
				remaining &= ~bit;
				if (NeutralizeNode(node, kCameraEntries[i].clearTranslate)) {
					if (!first) first = kCameraEntries[i].name;
					++cleared;
					if (!ancestorDirty) {
						if (dirtyRoots && dirtyCount < maxDirtyRoots) dirtyRoots[dirtyCount++] = node;
						ancestorDirty = true;
					}
				}
				break;
			}
		}
		if (!remaining) return;
		NiAVObject** kids = node->m_children.data;
		UInt16 end = node->m_children.Size();
		for (UInt16 i = 0; kids && i < end && remaining; ++i)
			if (kids[i]) WalkCamera(kids[i], keys, remaining, cleared, first, ancestorDirty, dirtyRoots, maxDirtyRoots, dirtyCount);
	}

	UInt32 Neutralize(NiNode* pivot)
	{
		if (!pivot) return 0;
		static const char* s_keys[kCount] = {};
		if (!s_keys[0])
			for (UInt32 i = 0; i < kCount; ++i)
				s_keys[i] = ((const char*(__cdecl*)(const char*))kAddr_InternString)(kEntries[i].name);
		UInt32 remaining = (1u << kCount) - 1;
		UInt32 cleared = 0;
		const char* first = nullptr;
		Walk(pivot, s_keys, remaining, cleared, first);
		static bool s_logged = false;
		if (cleared && !s_logged) {
			s_logged = true;
			Log("rider overlay: neutralized %u nvcs movement/tracking nodes (first %s)", cleared, first);
		}
		return cleared;
	}

	UInt32 NeutralizeCamera(NiNode* root, NiNode** dirtyRoots, UInt32 maxDirtyRoots)
	{
		if (!root) return 0;
		static const char* s_keys[kCameraCount] = {};
		if (!s_keys[0])
			for (UInt32 i = 0; i < kCameraCount; ++i)
				s_keys[i] = ((const char*(__cdecl*)(const char*))kAddr_InternString)(kCameraEntries[i].name);
		UInt32 remaining = (1u << kCameraCount) - 1;
		UInt32 cleared = 0;
		UInt32 dirtyCount = 0;
		const char* first = nullptr;
		WalkCamera(root, s_keys, remaining, cleared, first, false, dirtyRoots, maxDirtyRoots, dirtyCount);
		static bool s_logged = false;
		if (cleared && !s_logged) {
			s_logged = true;
			Log("rider overlay: neutralized %u third-person camera overlay nodes (first %s)", cleared, first);
		}
		return cleared;
	}
}
