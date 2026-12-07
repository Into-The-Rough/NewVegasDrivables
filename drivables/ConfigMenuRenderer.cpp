#include <Windows.h>
#include <d3d9.h>

#include "ConfigMenuRenderer.h"
#include "TexturePool.h"
#include "Log.h"
#include "../third_party/imgui/imgui.h"

#include <cstdint>
#include <cstring>
#include <vector>

namespace Drivables::ConfigMenuRenderer
{
	namespace
	{
		struct DrawVertex
		{
			float x, y, z, rhw;
			D3DCOLOR color;
			float u, v;
		};

		IDirect3DTexture9* s_fontTexture = nullptr;
		IDirect3DStateBlock9* s_stateBlock = nullptr;
		std::vector<DrawVertex> s_vertices;
		bool s_vertexWarning = false;
		bool s_drawLogged = false;
		bool s_drawWarning = false;

		bool InitFailed(IDirect3DDevice9* device, const char* step, HRESULT result, int width, int height)
		{
			LogScope scope;
			Log("config ui: %s failed hr=0x%08lX atlas=%dx%d cooperative=0x%08lX d3d9ex %d",
				step, (DWORD)result, width, height, (DWORD)device->TestCooperativeLevel(), RenderDeviceEx());
			Release();
			return false;
		}

		float Clamp(float value, float low, float high)
		{
			return value < low ? low : value > high ? high : value;
		}

		void SetupRenderState(IDirect3DDevice9* device, unsigned width, unsigned height)
		{
			D3DVIEWPORT9 viewport = { 0, 0, width, height, 0.0f, 1.0f };
			device->SetViewport(&viewport);
			device->SetPixelShader(nullptr);
			device->SetVertexShader(nullptr);
			device->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
			device->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
			device->SetRenderState(D3DRS_SHADEMODE, D3DSHADE_GOURAUD);
			device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
			device->SetRenderState(D3DRS_LIGHTING, FALSE);
			device->SetRenderState(D3DRS_ZENABLE, FALSE);
			device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
			device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
			device->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
			device->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
			device->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
			device->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
			device->SetRenderState(D3DRS_SCISSORTESTENABLE, TRUE);
			device->SetRenderState(D3DRS_FOGENABLE, FALSE);
			device->SetRenderState(D3DRS_RANGEFOGENABLE, FALSE);
			device->SetRenderState(D3DRS_SPECULARENABLE, FALSE);
			device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
			device->SetRenderState(D3DRS_CLIPPING, TRUE);
			device->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
			device->SetRenderState(D3DRS_COLORWRITEENABLE,
				D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN
				| D3DCOLORWRITEENABLE_BLUE | D3DCOLORWRITEENABLE_ALPHA);
			device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
			device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, TRUE);
			device->SetRenderState(D3DRS_SRCBLENDALPHA, D3DBLEND_ONE);
			device->SetRenderState(D3DRS_DESTBLENDALPHA, D3DBLEND_INVSRCALPHA);
			device->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
			device->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
			device->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
			device->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
			device->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
			device->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
			device->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
			device->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
			device->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
			device->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
			device->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
			device->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
			device->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
			device->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
			device->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
			device->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);
		}
	}

	bool Init(void* devicePointer, const unsigned char* pixels,
		int width, int height, void*& textureID)
	{
		textureID = nullptr;
		IDirect3DDevice9* device = (IDirect3DDevice9*)devicePointer;
		if (!device || !pixels || width <= 0 || height <= 0) {
			LogScope scope;
			Log("config ui: invalid atlas arguments hr=0x%08lX atlas=%dx%d device=%p pixels=%p",
				(DWORD)E_INVALIDARG, width, height, devicePointer, (const void*)pixels);
			return false;
		}
		Release();
		HRESULT hr = device->CreateTexture(width, height, 1, TextureUsage(), D3DFMT_A8R8G8B8,
			TexturePool(), &s_fontTexture, nullptr);
		if (FAILED(hr)) return InitFailed(device, "CreateTexture", hr, width, height);
		D3DLOCKED_RECT locked = {};
		hr = s_fontTexture->LockRect(0, &locked, nullptr, 0);
		if (FAILED(hr)) return InitFailed(device, "LockRect", hr, width, height);
		for (int y = 0; y < height; y++)
			memcpy((unsigned char*)locked.pBits + y * locked.Pitch,
				pixels + y * width * 4, width * 4);
		hr = s_fontTexture->UnlockRect(0);
		if (FAILED(hr)) return InitFailed(device, "UnlockRect", hr, width, height);
		hr = device->CreateStateBlock(D3DSBT_ALL, &s_stateBlock);
		if (FAILED(hr)) return InitFailed(device, "CreateStateBlock", hr, width, height);
		s_vertices.clear();
		s_vertices.reserve(16384);
		s_vertexWarning = false;
		s_drawLogged = false;
		s_drawWarning = false;
		textureID = s_fontTexture;
		return true;
	}

	void ReleaseStateBlock()
	{
		auto* block = s_stateBlock;
		s_stateBlock = nullptr;
		if (block) block->Release();
	}

	void Release()
	{
		ReleaseStateBlock();
		if (s_fontTexture) s_fontTexture->Release();
		s_fontTexture = nullptr;
		s_vertices.clear();
	}

	void RestoreEngineState()
	{
		if (s_stateBlock) s_stateBlock->Apply();
	}

	void CaptureEngineState()
	{
		if (s_stateBlock) s_stateBlock->Capture();
	}

	bool GetDisplaySize(void* devicePointer, float& width, float& height)
	{
		IDirect3DDevice9* device = (IDirect3DDevice9*)devicePointer;
		D3DVIEWPORT9 viewport = {};
		if (!device || FAILED(device->GetViewport(&viewport))
			|| !viewport.Width || !viewport.Height) return false;
		width = (float)viewport.Width;
		height = (float)viewport.Height;
		return true;
	}

	bool Render(ImDrawData* data, void* devicePointer)
	{
		static_assert(sizeof(ImDrawIdx) == 2);
		IDirect3DDevice9* device = (IDirect3DDevice9*)devicePointer;
		if (!data || !device || data->TotalVtxCount <= 0 || data->DisplaySize.x <= 0
			|| data->DisplaySize.y <= 0) return true;
		for (int listIndex = 0; listIndex < data->CmdLists.Size; listIndex++)
			if (data->CmdLists[listIndex]->VtxBuffer.Size > 0xFFFF) {
				if (!s_vertexWarning) {
					s_vertexWarning = true;
					Log("config ui: draw skipped, %d vertices in one list exceeds 16-bit indices",
						data->CmdLists[listIndex]->VtxBuffer.Size);
				}
				return false;
			}
		if (!s_stateBlock || FAILED(s_stateBlock->Capture())) {
			ReleaseStateBlock();
			if (FAILED(device->CreateStateBlock(D3DSBT_ALL, &s_stateBlock))
				|| FAILED(s_stateBlock->Capture())) return false;
		}
		unsigned width = (unsigned)data->DisplaySize.x;
		unsigned height = (unsigned)data->DisplaySize.y;
		//onframepresent runs before the engine's endscene, so this scene is already active
		SetupRenderState(device, width, height);
		const ImVec2 clipOffset = data->DisplayPos;
		const ImVec2 clipScale = data->FramebufferScale;

		uint32_t drawCalls = 0;
		HRESULT firstFailure = D3D_OK;
		for (int listIndex = 0; listIndex < data->CmdLists.Size; listIndex++) {
			const ImDrawList* list = data->CmdLists[listIndex];
			s_vertices.resize(list->VtxBuffer.Size);
			for (int vertexIndex = 0; vertexIndex < list->VtxBuffer.Size; vertexIndex++) {
				const ImDrawVert& source = list->VtxBuffer[vertexIndex];
				DrawVertex& target = s_vertices[vertexIndex];
				target.x = (source.pos.x - data->DisplayPos.x) * data->FramebufferScale.x;
				target.y = (source.pos.y - data->DisplayPos.y) * data->FramebufferScale.y;
				target.z = 0;
				target.rhw = 1;
				target.color = source.col;
				target.u = source.uv.x;
				target.v = source.uv.y;
			}

			for (int cmdIndex = 0; cmdIndex < list->CmdBuffer.Size; cmdIndex++) {
				const ImDrawCmd* cmd = &list->CmdBuffer[cmdIndex];
				if (cmd->UserCallback) {
					if (cmd->UserCallback == ImDrawCallback_ResetRenderState)
						SetupRenderState(device, width, height);
					else cmd->UserCallback(list, cmd);
					if (!s_stateBlock) return false;
					continue;
				}
				ImVec2 clipMin((cmd->ClipRect.x - clipOffset.x) * clipScale.x,
					(cmd->ClipRect.y - clipOffset.y) * clipScale.y);
				ImVec2 clipMax((cmd->ClipRect.z - clipOffset.x) * clipScale.x,
					(cmd->ClipRect.w - clipOffset.y) * clipScale.y);
				if (clipMax.x <= clipMin.x || clipMax.y <= clipMin.y) continue;
				RECT scissor = {
					(LONG)Clamp(clipMin.x, 0, (float)width),
					(LONG)Clamp(clipMin.y, 0, (float)height),
					(LONG)Clamp(clipMax.x, 0, (float)width),
					(LONG)Clamp(clipMax.y, 0, (float)height)
				};
				device->SetScissorRect(&scissor);
				device->SetTexture(0,
					(IDirect3DBaseTexture9*)(uintptr_t)cmd->GetTexID());
				const ImDrawIdx* indices = list->IdxBuffer.Data + cmd->IdxOffset;
				HRESULT result = device->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0,
					list->VtxBuffer.Size, cmd->ElemCount / 3, indices,
					D3DFMT_INDEX16, s_vertices.data(), sizeof(DrawVertex));
				drawCalls++;
				if (FAILED(result) && SUCCEEDED(firstFailure)) firstFailure = result;
			}
		}

		s_stateBlock->Apply();
		if (SUCCEEDED(firstFailure) && data->TotalIdxCount > 0 && !drawCalls)
			firstFailure = D3DERR_INVALIDCALL;
		if (FAILED(firstFailure)) {
			if (!s_drawWarning) {
				s_drawWarning = true;
				Log("config ui: draw failed %08X, calls %u vertices %d indices %d",
					(uint32_t)firstFailure, drawCalls, data->TotalVtxCount, data->TotalIdxCount);
			}
			return false;
		}
		if (!s_drawLogged) {
			s_drawLogged = true;
			Log("config ui: draw ok, calls %u vertices %d indices %d",
				drawCalls, data->TotalVtxCount, data->TotalIdxCount);
		}
		return true;
	}
}
