#include "nvse/GameAPI.h"
#include "nvse/nvse/SafeWrite.h"
#include "LoadingScreenPairing.h"
#include "Log.h"

#include <cstring>

//each loading menu advance sets the tip from the current entry but loads the next entry's image into the same slot
namespace Drivables::LoadingScreenPairing
{
	constexpr UInt32 kGate = 0x788B8E, kResume = 0x788B94, kSkip = 0x788C2E;
	//sub_78A9F0: mov eax,[edx+1DCh] (current entry) for the tip, [ebp-4] already holds the entry the image comes from
	constexpr UInt32 kTipSource = 0x78AA6E;
	constexpr UInt32 kDataHandler = 0x11C3F2C, kScreenList = 0x128, kMatchesLocation = 0x5A6EC0;
	constexpr UInt32 kMenuLocation = 0x1E8, kMenuFlags = 0x222, kMainMenuPool = 1 << 5;

	static UInt32 s_resume = kResume, s_skip = kSkip;

	static bool __cdecl KeepOpeningScreens(UInt8* menu, void* location)
	{
		if (!menu || !location || (*(UInt16*)(menu + kMenuFlags) & kMainMenuPool)) return false;
		UInt8* handler = *(UInt8**)kDataHandler;
		if (!handler) return false;
		for (UInt32* node = (UInt32*)(handler + kScreenList); node && node[0]; node = (UInt32*)node[1])
			if (ThisCall<bool>(kMatchesLocation, (void*)node[0], location)) return false;
		//the rebuild would have stored it, and sub_458180 only asks for a rebuild while it is unset
		*(void**)(menu + kMenuLocation) = location;
		return true;
	}

	static __declspec(naked) void RebuildGate()
	{
		__asm {
			push dword ptr [ebp + 8]
			push dword ptr [ebp - 0x10]
			call KeepOpeningScreens
			add esp, 8
			test al, al
			jnz keep
			mov edx, [ebp - 0x10]
			mov eax, [ebp + 8]
			jmp s_resume
		keep:
			jmp s_skip
		}
	}

	static void PairTipWithImage()
	{
		static const UInt8 kExpected[6] = { 0x8B, 0x82, 0xDC, 0x01, 0x00, 0x00 };
		static UInt8 kPatch[6] = { 0x8B, 0x45, 0xFC, 0x90, 0x90, 0x90 };
		if (memcmp((const void*)kTipSource, kExpected, sizeof(kExpected))) {
			Log("loading screens: tip source fix skipped, 0x%06X is already patched", kTipSource);
			return;
		}
		SafeWriteBuf(kTipSource, kPatch, sizeof(kPatch));
		Log("loading screens: tips follow their image");
	}

	void InitHooks()
	{
		PairTipWithImage();
		static const UInt8 kExpected[6] = { 0x8B, 0x55, 0xF0, 0x8B, 0x45, 0x08 };
		if (memcmp((const void*)kGate, kExpected, sizeof(kExpected))) {
			Log("loading screens: tip pairing fix skipped, 0x%06X is already patched", kGate);
			return;
		}
		WriteRelJump(kGate, (UInt32)RebuildGate);
		SafeWrite8(kGate + 5, 0x90);
		Log("loading screens: tip pairing fix installed");
	}
}
