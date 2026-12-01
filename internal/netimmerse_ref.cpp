#include "internal/netimmerse.h"

void __fastcall NiReleaseObject(NiRefObject* object)
{
	if (object) ThisCall<void>(0x401970,object);
}

NiRefObject** __stdcall NiReplaceObject(void* slot, NiRefObject* object)
{
	ThisCall<void>(0x66B0D0,slot,object);
	return (NiRefObject**)slot;
}

void __vectorcall NiNode::SetAlphaRecurse(float alpha)
{
	CdeclCall<void>(0xB6BB30,this,alpha);
}
