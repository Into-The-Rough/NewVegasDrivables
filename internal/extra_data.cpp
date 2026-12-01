#include "nvse/GameBSExtraData.h"

BSExtraData* BaseExtraList::GetByType(UInt32 xType) const
{
	return ((BSExtraData*(__thiscall*)(const BaseExtraList*, UInt8))0x410220)(this, (UInt8)xType);
}

SInt32 BaseExtraList::GetCount() const
{
	//the native getter locks extra-data access and returns a signed short, defaulting to one
	return ThisCall<SInt16>(0x418770, const_cast<BaseExtraList*>(this));
}
