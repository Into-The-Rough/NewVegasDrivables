#pragma once

#include "drivables/VertexShaderLayout.h"

namespace Drivables::TreeBend
{
	using SetupFn=UInt32(__thiscall*)(void*,NiGeometry*,const void*,const void*,void*,const void*,const void*,const NiTransform*,const NiBound*);
	using LodFn=UInt32(__thiscall*)(void*,BSTreeNode*);
	struct ShaderVtable {
		UInt8 pad00[0x68];
		SetupFn setup;
	};
	static_assert(offsetof(ShaderVtable,setup)==0x68);
	struct ModelVtable {
		UInt8 pad00[8];
		LodFn update;
	};
	static_assert(offsetof(ModelVtable,update)==8);
	struct BranchShader {
		UInt8 pad00[0x8C];
		VertexShaderView* shaders[30];
	};
	static_assert(offsetof(BranchShader,shaders)==0x8C);
	struct LeafShader {
		UInt8 pad00[0x36C];
		VertexShaderView* shaders[4];
	};
	static_assert(offsetof(LeafShader,shaders)==0x36C);
}
