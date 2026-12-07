#include <Windows.h>
#include <d3d9.h>
#include "RacePodiumTexture.h"
#include "RacePodiumPolicy.h"
#include "TexturePool.h"

namespace Drivables::RacePodiumTexture {
	void* Bound(void* device)
	{
		IDirect3DSurface9* surface = nullptr;
		return device && SUCCEEDED(((IDirect3DDevice9*)device)->GetRenderTarget(0, &surface)) ? surface : nullptr;
	}

	static void Copy(const D3DLOCKED_RECT& from, const D3DLOCKED_RECT& to, unsigned size)
	{
		for (unsigned y = 0; y < size; y++) {
			const DWORD* source = (const DWORD*)((const BYTE*)from.pBits + y * from.Pitch);
			DWORD* target = (DWORD*)((BYTE*)to.pBits + y * to.Pitch);
			//the lighting shaders' alpha is no coverage mask
			for (unsigned x = 0; x < size; x++) target[x] = source[x] | 0xFF000000;
		}
	}

	void* Make(void* devicePointer, void* surfacePointer, unsigned size, unsigned clear)
	{
		IDirect3DDevice9* device = (IDirect3DDevice9*)devicePointer;
		IDirect3DSurface9* target = (IDirect3DSurface9*)surfacePointer;
		IDirect3DSurface9* copy = nullptr;
		IDirect3DTexture9* texture = nullptr;
		D3DSURFACE_DESC desc = {};
		D3DLOCKED_RECT from = {}, to = {};
		//a lost device binds nothing, so whatever was bound before is checked for being the capture
		bool read = device && target && SUCCEEDED(target->GetDesc(&desc)) && desc.Width == size && desc.Height == size
			&& (desc.Usage & D3DUSAGE_RENDERTARGET) && desc.MultiSampleType == D3DMULTISAMPLE_NONE
			&& (desc.Format == D3DFMT_X8R8G8B8 || desc.Format == D3DFMT_A8R8G8B8)
			&& SUCCEEDED(device->CreateOffscreenPlainSurface(size, size, desc.Format, D3DPOOL_SYSTEMMEM, &copy, nullptr))
			&& SUCCEEDED(device->GetRenderTargetData(target, copy))
			&& SUCCEEDED(copy->LockRect(&from, nullptr, D3DLOCK_READONLY));
		if (read) {
			if (RacePodiumPolicy::Drawn((const unsigned*)from.pBits, size, size, (unsigned)from.Pitch, clear)
				&& SUCCEEDED(device->CreateTexture(size, size, 1, TextureUsage(), D3DFMT_A8R8G8B8, TexturePool(), &texture, nullptr))) {
				if (SUCCEEDED(texture->LockRect(0, &to, nullptr, 0))) {
					Copy(from, to, size);
					texture->UnlockRect(0);
				} else {
					texture->Release();
					texture = nullptr;
				}
			}
			copy->UnlockRect();
		}
		if (copy) copy->Release();
		if (target) target->Release();
		return texture;
	}

	void Free(void* texture)
	{
		if (texture) ((IDirect3DTexture9*)texture)->Release();
	}
}
