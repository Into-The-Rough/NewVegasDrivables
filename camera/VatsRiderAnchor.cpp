#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/Log.h"
#include "drivables/SceneApi.h"
#include "VatsRiderAnchor.h"

namespace Drivables::VatsRiderAnchor {
	using GetChild = NiAVObject*(__thiscall*)(NiNode*, UInt32);
	static CallDetour s_getChild;

	static NiAVObject* __fastcall ShooterAnchor(NiNode* bip, void*, UInt32 index)
	{
		auto* child = reinterpret_cast<GetChild>(s_getChild.GetOverwrittenAddr())(bip, index);
		if (!child) return nullptr;
		static NiFixedString pivotName = NiFixedString::Intern(kRiderPivotName);
		if (!(child->m_blockName == pivotName)) return child;

		//vats takes bip01's first child, the seat pivot wraps that bone
		static NiFixedString boneName = NiFixedString::Intern("Bip01 NonAccum");
		NiAVObject* bone = child->GetObjectByName(&boneName);
		if (!bone) return child;

		static bool logged = false;
		if (!logged) {
			logged = true;
			Log("vats: shooter anchor restored, rider pivot z %.1f, nonaccum z %.1f",
				child->m_transformWorld.translate.z, bone->m_transformWorld.translate.z);
		}
		return bone;
	}

	void InitHooks()
	{
		if (!s_getChild.GetOverwrittenAddr() && !s_getChild.ReplaceCall(0x9C77EB, UInt32(ShooterAnchor)))
			Log("vats: shooter anchor hook skipped, expected a call");
	}
}
