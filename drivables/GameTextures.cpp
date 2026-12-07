#include <Windows.h>
#include <d3d9.h>
#include <d3dx9.h>
#include "GameTextures.h"
#include "GameFiles.h"
#include "TexturePool.h"
#include "Log.h"

#include <string>
#include <map>
#include <vector>

namespace Drivables::GameTextures
{
	struct Entry
	{
		IDirect3DTexture9* texture = nullptr;
		float width = 0, height = 0;
	};

	static IDirect3DDevice9* s_device = nullptr;
	static std::map<std::string, Entry, std::less<>> s_cache;

	void SetDevice(void* device)
	{
		if (device == s_device) return;
		Release();
		s_device = (IDirect3DDevice9*)device;
	}

	void Release()
	{
		for (auto& item : s_cache)
			if (item.second.texture) item.second.texture->Release();
		s_cache.clear();
		s_device = nullptr;
	}

	Texture Get(const char* path)
	{
		if (!s_device || !path || !*path) return {};
		auto found = s_cache.find(path);
		if (found == s_cache.end()) {
			Entry entry;
			std::string full = std::string("Textures\\") + path;
			std::vector<uint8_t> data;
			if (GameFiles::Read(full.c_str(), GameFiles::kTextures, data)) {
				D3DXIMAGE_INFO info = {};
				HRESULT result = D3DXCreateTextureFromFileInMemoryEx(s_device, data.data(), (UINT)data.size(),
					D3DX_DEFAULT_NONPOW2, D3DX_DEFAULT_NONPOW2, D3DX_FROM_FILE, TextureUsage(), D3DFMT_UNKNOWN,
					TexturePool(), D3DX_FILTER_NONE, D3DX_FILTER_BOX, 0, &info, nullptr, &entry.texture);
				if (FAILED(result))
					Log("game textures: decode failed: %s (%u bytes, HRESULT %08X)", full.c_str(),
						(unsigned)data.size(), (unsigned)result);
				else {
					entry.width = (float)info.Width;
					entry.height = (float)info.Height;
				}
			}
			found = s_cache.emplace(path, entry).first;
		}
		const Entry& entry = found->second;
		if (!entry.texture) return {};
		return { (ImTextureID)(uintptr_t)entry.texture, entry.width, entry.height };
	}
}
