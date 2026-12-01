#include "nvse/GameForms.h"
#include "drivables/SceneApi.h"
#include <cmath>

NiVector3 Drivables::SceneWorldAngles(const NiMatrix33& m)
{
	//ToEulerPRY is in the unlinked jip math unit; inverse of the native xyz matrix
	float pitchSin = -m.cr[0][2];
	if (pitchSin < -1.0f) pitchSin = -1.0f;
	else if (pitchSin > 1.0f) pitchSin = 1.0f;
	return { atan2f(m.cr[1][2], m.cr[2][2]), asinf(pitchSin),
		atan2f(m.cr[0][1], m.cr[0][0]) };
}

//the full jip math/gameforms translation units are not linked by this plugin
NiTransform& __fastcall NiTransform::GetInverse(NiTransform& out)
{
	ThisCall(0x4B4880, this, &out);
	return out;
}

NiMatrix33& __fastcall NiMatrix33::MultiplyMatrices(const NiMatrix33& rhs)
{
	//rendering optimisations write directly to the output; it must not alias either input.
	NiMatrix33 product;
	ThisCall(Drivables::kAddr_MatrixMultiply, this, &product, &rhs);
	*this = product;
	return *this;
}

__m128 __vectorcall NiMatrix33::MultiplyVector(__m128 vector) const
{
	NiVector3 input(vector), out;
	ThisCall(0x4B4500, const_cast<NiMatrix33*>(this), &out, &input);
	return _mm_set_ps(0, out.z, out.y, out.x);
}

__m128 __vectorcall NiMatrix33::MultiplyVectorInv(__m128 vector) const
{
	NiVector3 input(vector), out;
	//cdecl vector times matrix, returns the separate out pointer
	CdeclCall<NiVector3*>(0x4B3AE0, &out, &input, this);
	return _mm_set_ps(0, out.z, out.y, out.x);
}

TESObjectCELL* __vectorcall TESWorldSpace::GetCellAtPos(__m128 position) const
{
	NiVector3 point(position);
	return ThisCall<TESObjectCELL*>(0x587550, const_cast<TESWorldSpace*>(this), &point);
}
