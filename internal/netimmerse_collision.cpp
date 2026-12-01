#include "internal/netimmerse.h"

__declspec(naked) void __fastcall NiNode::ToggleCollision(UInt8 flag)
{
	__asm
	{
		mov		eax, [ecx+0x1C]
		test	eax, eax
		jz		noColObj
		mov		eax, [eax+0x10]
		test	eax, eax
		jz		noColObj
		push	ecx
		mov		ecx, [eax+8]
		and     byte ptr [ecx+0x2D], 0xBF
		or      [ecx+0x2D], dl
		push	edx
		mov		ecx, eax
		mov		eax, [ecx]
		call	dword ptr [eax+0xC4]
		pop		edx
		pop		ecx
	noColObj:
		movzx	eax, word ptr [ecx+0xA6]
		test	eax, eax
		jz		done
		push	esi
		push	edi
		mov		esi, [ecx+0xA0]
		mov		edi, eax
		ALIGN 16
	iterHead:
		dec		edi
		js		iterEnd
		mov		ecx, [esi]
		add		esi, 4
		test	ecx, ecx
		jz		iterHead
		mov		eax, [ecx]
		cmp		dword ptr [eax+0xC], ADDR_ReturnThis
		jnz		iterHead
		call	NiNode::ToggleCollision
		jmp		iterHead
		ALIGN 16
	iterEnd:
		pop		edi
		pop		esi
	done:
		retn
	}
}
