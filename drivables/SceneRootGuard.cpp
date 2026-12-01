#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "SceneRootGuard.h"
#include "Log.h"

namespace Drivables::SceneRootGuard
{
	typedef NiAVObject* (__thiscall* SetLinkedRefFn)(NiAVObject*, TESObjectREFR*);
	static CallDetour s_setLinkedRef;
	static volatile LONG s_logged;
	constexpr LONG kLogLimit = 32;

	static NiAVObject* __fastcall SetLinkedRef(NiAVObject* node, void*, TESObjectREFR* ref)
	{
		//set3d passes plain marker ninodes here; 0x56c7d0 writes bsfadenode::linkedobj at +0xcc
		if (node && node->GetFadeNode())
			return ((SetLinkedRefFn)s_setLinkedRef.GetOverwrittenAddr())(node, ref);
		if (InterlockedCompareExchange(&s_logged, 0, 0) < kLogLimit
			&& InterlockedIncrement(&s_logged) <= kLogLimit)
			Log("scene root guard: skipped fade owner write, ref %08X base %08X node %p vtable %p",
				ref ? ref->refID : 0, ref && ref->baseForm ? ref->baseForm->refID : 0,
				node, node ? *(void**)node : nullptr);
		return node;
	}

	void InitHooks()
	{
		if (s_setLinkedRef.GetOverwrittenAddr()) return;
		//e8 call, thiscall(node, ref), returns node in eax and removes one stack argument
		if (!s_setLinkedRef.ReplaceCall(0x570D97, (UInt32)SetLinkedRef)) {
			Log("scene root guard: Set3D owner call is not E8; guard not installed");
			return;
		}
		Log("scene root guard: installed, original %08X", s_setLinkedRef.GetOverwrittenAddr());
	}
}
