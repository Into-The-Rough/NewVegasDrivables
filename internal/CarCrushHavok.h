#pragma once
#include <cstddef>

namespace CarCrushHavok
{
	struct Triangle { UInt16 index[3],welding; };
	struct Subshape { UInt32 filter,vertices,material; };
	struct Data : NiObject {
		UInt32 triangleCount,vertexCount;
		UInt16 subshapeCount,pad12;
		Triangle* triangles;
		NiVector3* vertices;
		UInt32 unk1C;
		void* compressed;
		Subshape* subshapes;
		UInt32 unk28[2];
	};
	struct Packed {
		UInt8 prefix[0x84];
		Data* data;
		UInt8 pad88[8];
		hkVector4 scale;
		float radius;
	};
	struct Code { UInt8 prefix[0x10]; hkVector4 offset; };
	struct Mopp {
		UInt8 prefix[0x14];
		Code* code;
		UInt8 pad18[0x1C];
		hkpShape* child;
		UInt8 pad38[8];
		Code* originalCode;
	};
	struct alignas(16) PackedInfo {
		UInt32 material;
		Data* data;
		float radius;
		UInt32 pad;
		hkVector4 scale;
	};
	struct MoppInfo { UInt32 material; hkpShape* child; void* code; float scale; };
	static_assert(sizeof(Triangle)==8 && sizeof(Subshape)==12 && sizeof(Data)==0x30);
	static_assert(offsetof(Data,triangleCount)==0x08 && offsetof(Data,vertexCount)==0x0C);
	static_assert(offsetof(Data,subshapeCount)==0x10 && offsetof(Data,triangles)==0x14);
	static_assert(offsetof(Data,vertices)==0x18 && offsetof(Data,compressed)==0x20 && offsetof(Data,subshapes)==0x24);
	static_assert(offsetof(Packed,data)==0x84 && offsetof(Packed,scale)==0x90 && offsetof(Packed,radius)==0xA0);
	static_assert(offsetof(Mopp,code)==0x14 && offsetof(Mopp,child)==0x34 && offsetof(Mopp,originalCode)==0x40);
	static_assert(offsetof(Code,offset)==0x10);
	static_assert(sizeof(PackedInfo)==0x20 && offsetof(PackedInfo,data)==4 && offsetof(PackedInfo,radius)==8 && offsetof(PackedInfo,scale)==0x10);
	static_assert(sizeof(MoppInfo)==0x10 && offsetof(MoppInfo,child)==4 && offsetof(MoppInfo,code)==8 && offsetof(MoppInfo,scale)==0x0C);

	inline void Retain(hkReferencedObject* object) { if (object) ThisCall<void>(0xC90510,object); }
	inline void Release(hkReferencedObject* object) { if (object) ThisCall<void>(0xC905B0,object); }
	inline void GamePoint(hkVector4& out,const NiVector3& point) { CdeclCall<void>(0x4A3E00,&out,&point); }
	inline void* Allocate(unsigned bytes)
	{
		//packed arrays use the game heap, whose sdk allocator is in the unlinked utility.cpp
		return ThisCall<void*>(0xAA3E40,(void*)GAME_HEAP,bytes);
	}
}
