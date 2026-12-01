#include <d3dx9.h>
#include "drivables/TreeBendDevice.h"
#include "drivables/RenderDevice.h"
#include "drivables/Log.h"
#include "dynamics/TreeBendShader.h"
#include <cstring>

namespace Drivables::TreeBend::DeviceApi
{
	using AssembleFn=decltype(&D3DXAssembleShader);
	using DisassembleFn=decltype(&D3DXDisassembleShader);
	static AssembleFn s_assemble=nullptr;
	static DisassembleFn s_disassemble=nullptr;

	static IDirect3DDevice9* Device() { return (IDirect3DDevice9*)GetRenderDevice(); }
	bool Replacement(void* shader, bool leaf, void*& out)
	{
		out=nullptr;
		auto device=Device();
		if (!shader || !device || !s_assemble || !s_disassemble) {
			Log("treebend: missing %s shader or renderer (%p, %p)",leaf ? "leaf" : "branch",shader,device); return false;
		}
		auto original=(IDirect3DVertexShader9*)shader;
		UINT size=0;
		auto hr=original->GetFunction(nullptr,&size);
		if (FAILED(hr) || !size || size>65536) {
			Log("treebend: shader bytecode size failed, hr %08X bytes %u",(unsigned)hr,size); return false;
		}
		std::vector<DWORD> bytes((size+3)/4);
		ID3DXBuffer* assembly=nullptr; ID3DXBuffer* binary=nullptr; ID3DXBuffer* errors=nullptr;
		bool ok=[&]() {
			hr=original->GetFunction(bytes.data(),&size);
			if (FAILED(hr)) { Log("treebend: shader bytecode read failed, hr %08X",(unsigned)hr); return false; }
			hr=s_disassemble(bytes.data(),FALSE,nullptr,&assembly);
			if (FAILED(hr) || !assembly) { Log("treebend: shader disassembly failed, hr %08X",(unsigned)hr); return false; }
			const char* text=(const char*)assembly->GetBufferPointer();
			//reloads may hand back a cached shader we already patched
			if (strstr(text,"def c92, 0, 1, 0, 0") && strstr(text,"mul r9.w, r10.z, r10.z") && strstr(text,"c90.yzzw")) return true;
			std::string patched;
			if (!TreeBendShader::Patch(text,leaf,patched)) {
				Log("treebend: unsupported %s shader, %u bytes; original assembly follows",leaf ? "leaf" : "branch",size);
				LogRaw(text,(unsigned)std::strlen(text)); return false;
			}
			hr=s_assemble(patched.c_str(),(UINT)patched.size(),nullptr,nullptr,0,&binary,&errors);
			if (errors) Log("treebend: shader assembly: %s",(char*)errors->GetBufferPointer());
			if (FAILED(hr) || !binary) { Log("treebend: shader assembly failed, hr %08X",(unsigned)hr); return false; }
			hr=device->CreateVertexShader((DWORD*)binary->GetBufferPointer(),(IDirect3DVertexShader9**)&out);
			if (FAILED(hr)) { Log("treebend: shader creation failed, hr %08X",(unsigned)hr); return false; }
			return true;
		}();
		if (errors) errors->Release();
		if (binary) binary->Release();
		if (assembly) assembly->Release();
		return ok;
	}

	bool Init()
	{
		auto module=GetModuleHandleA("d3dx9_38.dll");
		if (!module || !Device()) return false;
		s_assemble=(AssembleFn)GetProcAddress(module,"D3DXAssembleShader");
		s_disassemble=(DisassembleFn)GetProcAddress(module,"D3DXDisassembleShader");
		return s_assemble && s_disassemble;
	}
	void ReleaseShader(void* shader) { if (shader) ((IDirect3DVertexShader9*)shader)->Release(); }
	bool Upload(const float* values)
	{
		auto device=Device();
		return device && SUCCEEDED(device->SetVertexShaderConstantF(90,values,1));
	}
}
