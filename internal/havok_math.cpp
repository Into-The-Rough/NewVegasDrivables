#include "internal/havok.h"

//the full jip havok/utility units are not linked; this is their matrix primitive and xyz mask
alignas(16) static const UInt32 kHavokXyzMask[4] = {0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0};
__declspec(naked) __m128 __vectorcall hkMatrix3x4::MultiplyVector(__m128 vec) const
{
	__asm
	{
		movaps xmm1, xmm0
		andps xmm1, kHavokXyzMask
		xorps xmm3, xmm3
		movaps xmm0, [ecx]
		mulps xmm0, xmm1
		haddps xmm0, xmm3
		haddps xmm0, xmm3
		movaps xmm2, [ecx+0x10]
		mulps xmm2, xmm1
		haddps xmm2, xmm3
		haddps xmm2, xmm3
		unpcklps xmm0, xmm2
		movaps xmm2, [ecx+0x20]
		mulps xmm2, xmm1
		haddps xmm2, xmm3
		haddps xmm2, xmm3
		unpcklpd xmm0, xmm2
		retn
	}
}
