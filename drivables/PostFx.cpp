#include <windows.h>
#include <d3d9.h>
#include <d3dx9.h>
#include <cstdio>
#include <sys/types.h>
#include <sys/stat.h>
#include <cstdint>
#include <cstring>
#include "drivables/Log.h"
#include "drivables/PostFx.h"

namespace PostFx
{
	const unsigned kFrameSites[kFrameSiteCount] = { 0x87074B, 0x87075E };
	constexpr uint32_t kAddr_Renderer = 0x11F4748;		//NiDX9Renderer singleton, device at +0x288
	constexpr uint32_t kFVF_Quad = D3DFVF_XYZ | D3DFVF_TEX1;

	struct QuadVertex { float x, y, z, u, v; };

	//one effect file, reloaded when it or the file it includes is saved
	struct Pass {
		const char* name;
		const char* path;
		const char* include;
		ID3DXEffect* effect = nullptr;
		time_t mtime = 0, includeMTime = 0;
		DWORD checkTick = 0, retryTick = 0;
		bool parked = false;
	};
	static Pass s_thermal = {"thermal", "Data\\Shaders\\NewVegasDrivables\\Thermal.fx",
		"Data\\Shaders\\NewVegasDrivables\\ThermalPalette.hlsl"};
	static Pass s_rain = {"glass rain", "Data\\Shaders\\NewVegasDrivables\\GlassRain.fx", nullptr};

	typedef int(__thiscall* FrameRenderFn)(void*, void*, int);
	static FrameRenderFn s_origFrame[kFrameSiteCount] = {};

	static IDirect3DVertexBuffer9* s_quad = nullptr;
	static IDirect3DTexture9* s_scene = nullptr;
	static IDirect3DSurface9* s_sceneSurface = nullptr;
	static uint32_t s_sceneW = 0, s_sceneH = 0;
	static D3DFORMAT s_sceneFormat = D3DFMT_UNKNOWN;
	static IDirect3DTexture9* s_heat = nullptr;
	static IDirect3DSurface9* s_heatSurface = nullptr;
	static D3DSURFACE_DESC s_heatDesc = {};
	static bool s_heatCaptured = false;
	static int s_heatStatus = -1;
	static DWORD s_heatRetryTick = 0;
	static IDirect3DStateBlock9* s_state = nullptr;
	static bool s_active = false;
	static bool s_blackHot = false;
	static float s_flash = 0, s_pulse = 0;
	static bool s_loggedFrame = false;
	static uint32_t s_failures = 0;
	static float s_rainWet = 0, s_rainSeconds = 0, s_rainRun = 0, s_rainAir = 0, s_rainTrail = 0;
	static bool s_rainShown = false;

	static IDirect3DDevice9* Device()
	{
		uint8_t* renderer = *(uint8_t**)kAddr_Renderer;
		return renderer ? *(IDirect3DDevice9**)(renderer + 0x288) : nullptr;
	}

	template <typename T> static void Drop(T*& p)
	{
		if (p) {
			p->Release();
			p = nullptr;
		}
	}

	static void ReleaseDeviceResources()
	{
		Drop(s_state);
		Drop(s_sceneSurface);
		Drop(s_scene);
		Drop(s_quad);
		Drop(s_heatSurface);
		Drop(s_heat);
		s_heatDesc = {};
		s_heatCaptured = false;
		s_sceneW = s_sceneH = 0;
		s_sceneFormat = D3DFMT_UNKNOWN;
	}

	static void ReleaseEffect(Pass& pass)
	{
		Drop(pass.effect);
		pass.mtime = 0;
		pass.includeMTime = 0;
		pass.parked = false;
	}

	//an effect keeps a state block of its own, which a device reset must not find
	static void Park(Pass& pass)
	{
		if (!pass.effect || pass.parked) return;
		pass.effect->OnLostDevice();
		pass.parked = true;
	}

	static time_t EffectMTime(const char* path)
	{
		struct _stat st;
		return _stat(path, &st) == 0 ? st.st_mtime : 0;
	}

	static bool LoadEffect(IDirect3DDevice9* device, Pass& pass)
	{
		ReleaseEffect(pass);
		ID3DXBuffer* errors = nullptr;
		HRESULT hr = D3DXCreateEffectFromFileA(device, pass.path, nullptr, nullptr,
			D3DXSHADER_OPTIMIZATION_LEVEL3, nullptr, &pass.effect, &errors);
		if (FAILED(hr) || !pass.effect) {
			Log("postfx: %s effect failed %08X: %s", pass.name, (uint32_t)hr,
				errors ? (const char*)errors->GetBufferPointer() : "no compiler output");
			Drop(errors);
			Drop(pass.effect);
			pass.retryTick = GetTickCount() + 3000;
			return false;
		}
		Drop(errors);
		pass.mtime = EffectMTime(pass.path);
		pass.includeMTime = pass.include ? EffectMTime(pass.include) : 0;
		Log("postfx: %s effect loaded", pass.name);
		return true;
	}

	//a saved edit to the .fx recompiles within a second while the pass is on
	static void ReloadIfEdited(IDirect3DDevice9* device, Pass& pass)
	{
		DWORD now = GetTickCount();
		if (now - pass.checkTick < 1000) return;
		pass.checkTick = now;
		if (!pass.effect) {
			if (now >= pass.retryTick) LoadEffect(device, pass);
			return;
		}
		time_t mt = EffectMTime(pass.path);
		time_t include = pass.include ? EffectMTime(pass.include) : 0;
		if ((mt && mt != pass.mtime) || (include && include != pass.includeMTime)) {
			Log("postfx: %s effect edited, reloading", pass.name);
			LoadEffect(device, pass);
		}
	}

	static bool EnsureSceneCopy(IDirect3DDevice9* device, const D3DSURFACE_DESC& desc)
	{
		if (s_scene && s_sceneW == desc.Width && s_sceneH == desc.Height && s_sceneFormat == desc.Format)
			return true;
		Drop(s_sceneSurface);
		Drop(s_scene);
		HRESULT hr = device->CreateTexture(desc.Width, desc.Height, 1, D3DUSAGE_RENDERTARGET,
			desc.Format, D3DPOOL_DEFAULT, &s_scene, nullptr);
		if (FAILED(hr) || !s_scene) {
			Log("postfx: scene copy %ux%u fmt %u failed %08X", desc.Width, desc.Height,
				(uint32_t)desc.Format, (uint32_t)hr);
			return false;
		}
		if (FAILED(s_scene->GetSurfaceLevel(0, &s_sceneSurface))) {
			Drop(s_scene);
			return false;
		}
		s_sceneW = desc.Width;
		s_sceneH = desc.Height;
		s_sceneFormat = desc.Format;
		return true;
	}

	static bool EnsureQuad(IDirect3DDevice9* device)
	{
		if (s_quad) return true;
		if (FAILED(device->CreateVertexBuffer(4 * sizeof(QuadVertex), D3DUSAGE_WRITEONLY,
			kFVF_Quad, D3DPOOL_DEFAULT, &s_quad, nullptr)) || !s_quad) return false;
		QuadVertex verts[4] = {
			{ -1.0f,  1.0f, 1.0f, 0, 0 },
			{ -1.0f, -1.0f, 1.0f, 0, 1.0f },
			{  1.0f,  1.0f, 1.0f, 1.0f, 0 },
			{  1.0f, -1.0f, 1.0f, 1.0f, 1.0f } };
		void* data = nullptr;
		if (FAILED(s_quad->Lock(0, 0, &data, 0))) {
			Drop(s_quad);
			return false;
		}
		memcpy(data, verts, sizeof verts);
		s_quad->Unlock();
		return true;
	}

	void CaptureHeat(void* nativeTexture)
	{
		IDirect3DBaseTexture9* texture = (IDirect3DBaseTexture9*)nativeTexture;
		if (!s_active || !texture || texture->GetType() != D3DRTYPE_TEXTURE) return;
		DWORD now = GetTickCount();
		if (s_heatRetryTick && (LONG)(now - s_heatRetryTick) < 0) return;
		IDirect3DDevice9* device = Device();
		if (!device || device->TestCooperativeLevel() != D3D_OK) return;
		IDirect3DSurface9* source = nullptr;
		if (FAILED(((IDirect3DTexture9*)texture)->GetSurfaceLevel(0, &source)) || !source) return;
		D3DSURFACE_DESC desc = {};
		HRESULT hr = source->GetDesc(&desc);
		if (SUCCEEDED(hr) && (!s_heat || desc.Width != s_heatDesc.Width
			|| desc.Height != s_heatDesc.Height || desc.Format != s_heatDesc.Format)) {
			Drop(s_heatSurface);
			Drop(s_heat);
			s_heatDesc = {};
			hr = device->CreateTexture(desc.Width, desc.Height, 1, D3DUSAGE_RENDERTARGET,
				desc.Format, D3DPOOL_DEFAULT, &s_heat, nullptr);
			if (SUCCEEDED(hr) && s_heat) hr = s_heat->GetSurfaceLevel(0, &s_heatSurface);
			if (SUCCEEDED(hr) && s_heatSurface) s_heatDesc = desc;
			else { Drop(s_heatSurface); Drop(s_heat); }
		}
		if (SUCCEEDED(hr) && s_heatSurface)
			hr = device->StretchRect(source, nullptr, s_heatSurface, nullptr, D3DTEXF_NONE);
		source->Release();
		s_heatCaptured = SUCCEEDED(hr) && s_heatSurface;
		if (!s_heatCaptured) {
			s_heatRetryTick = now + 3000;
			Log("postfx: heat copy failed %08X, retry in 3s", (uint32_t)hr);
		}
	}

	//0xE736B0 calls every function 0x86BAE0 registered with 1 before the device resets and 0 after, and a
	//reset fails while anything from the default pool or a live effect's own block is still held
	static bool OnDeviceReset(bool before, void*)
	{
		if (before) {
			ReleaseDeviceResources();
			Park(s_thermal);
			Park(s_rain);
		}
		return true;
	}

	static void WatchReset()
	{
		static bool s_watched = false;
		void* renderer = *(void**)kAddr_Renderer;
		if (s_watched || !renderer) return;
		s_watched = true;
		((unsigned(__thiscall*)(void*, bool (*)(bool, void*), void*))0x86BAE0)(renderer, OnDeviceReset, nullptr);
	}

	static bool CopyFrame(IDirect3DDevice9* device, IDirect3DSurface9* bb, const D3DSURFACE_DESC& desc)
	{
		return EnsureSceneCopy(device, desc) && EnsureQuad(device)
			&& SUCCEEDED(device->StretchRect(bb, nullptr, s_sceneSurface, nullptr, D3DTEXF_NONE));
	}

	static void CopyFailed()
	{
		if (++s_failures <= 60) return;
		Log("postfx: pass giving up after repeated failures");
		ReleaseDeviceResources();
		s_failures = 0;
	}

	//state blocks restore everything but the bound targets, those are put back by the caller
	static void Paint(IDirect3DDevice9* device, Pass& pass, IDirect3DSurface9* bb, const D3DSURFACE_DESC& desc)
	{
		if (pass.parked) {
			pass.effect->OnResetDevice();
			pass.parked = false;
		}
		if (!s_state && FAILED(device->CreateStateBlock(D3DSBT_ALL, &s_state))) s_state = nullptr;
		if (!s_state || FAILED(s_state->Capture())) return;
		device->SetRenderTarget(0, bb);
		D3DVIEWPORT9 vp = {0, 0, desc.Width, desc.Height, 0, 1.0f};
		device->SetViewport(&vp);
		device->SetRenderState(D3DRS_ZENABLE, FALSE);
		device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
		device->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
		device->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
		device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
		device->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
		device->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
		device->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
		device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
		device->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
		device->SetFVF(kFVF_Quad);
		device->SetStreamSource(0, s_quad, 0, sizeof(QuadVertex));
		pass.effect->SetTexture("SceneTex", s_scene);
		UINT passes = 0;
		if (SUCCEEDED(pass.effect->SetTechnique(pass.effect->GetTechnique(0)))
			&& SUCCEEDED(pass.effect->Begin(&passes, 0))) {
			for (UINT p = 0; p < passes; p++) {
				if (FAILED(pass.effect->BeginPass(p))) continue;
				device->DrawPrimitive(D3DPT_TRIANGLESTRIP, 0, 2);
				pass.effect->EndPass();
			}
			pass.effect->End();
		}
		s_state->Apply();
		//an effect keeps a reference on every texture it is handed
		pass.effect->SetTexture("SceneTex", nullptr);
	}

	static void PaintRain(IDirect3DDevice9* device, IDirect3DSurface9* bb, const D3DSURFACE_DESC& desc)
	{
		ReloadIfEdited(device, s_rain);
		if (!s_rain.effect) return;
		if (!CopyFrame(device, bb, desc)) {
			CopyFailed();
			return;
		}
		s_failures = 0;
		if (!s_rainShown) {
			s_rainShown = true;
			Log("postfx: first glass rain frame back %ux%u fmt %u", desc.Width, desc.Height, (uint32_t)desc.Format);
		}
		D3DXVECTOR4 params(s_rainWet, s_rainSeconds, s_rainRun, s_rainAir);
		D3DXVECTOR4 flow(s_rainTrail, 0, 0, 0);
		D3DXVECTOR4 res((float)desc.Width, (float)desc.Height, 1.0f / desc.Width, 1.0f / desc.Height);
		s_rain.effect->SetVector("RainParams", &params);
		s_rain.effect->SetVector("RainFlow", &flow);
		s_rain.effect->SetVector("RainRes", &res);
		Paint(device, s_rain, bb, desc);
	}

	static void PaintThermal(IDirect3DDevice9* device, IDirect3DSurface9* bb, IDirect3DSurface9* prevRT,
		const D3DSURFACE_DESC& desc)
	{
		ReloadIfEdited(device, s_thermal);
		if (!s_thermal.effect) return;
		bool ok = CopyFrame(device, bb, desc);
		IDirect3DTexture9* heat = s_heatCaptured ? s_heat : nullptr;
		if (!s_loggedFrame) {
			s_loggedFrame = true;
			D3DSURFACE_DESC hd = {};
			if (heat) heat->GetLevelDesc(0, &hd);
			Log("postfx: first thermal frame back %ux%u fmt %u bound %s heat %s %ux%u fmt %u copy %s",
				desc.Width, desc.Height, (uint32_t)desc.Format, prevRT == bb ? "yes" : "no",
				heat ? "captured" : "missing", hd.Width, hd.Height, (uint32_t)hd.Format,
				ok ? "ok" : "failed");
		}
		if (s_heatStatus != (heat ? 1 : 0)) {
			s_heatStatus = heat ? 1 : 0;
			Log("postfx: heat mask %s, palette %s", heat ? "captured" : "unavailable",
				s_blackHot ? "black hot" : "white hot");
		}
		if (!ok) {
			CopyFailed();
			return;
		}
		s_failures = 0;
		float t = (float)(GetTickCount() % 100000) * 0.001f;
		D3DXVECTOR4 params((float)(s_blackHot ? 1 : 0), t, s_flash, s_pulse);
		D3DXVECTOR4 res((float)desc.Width, (float)desc.Height, 1.0f / desc.Width, 1.0f / desc.Height);
		s_thermal.effect->SetTexture("HeatTex", heat);
		s_thermal.effect->SetFloat("HeatAvailable", heat ? 1.0f : 0.0f);
		s_thermal.effect->SetVector("ThermalParams", &params);
		s_thermal.effect->SetVector("ThermalRes", &res);
		Paint(device, s_thermal, bb, desc);
		s_thermal.effect->SetTexture("HeatTex", nullptr);
	}

	//the thermal camera looks out from under the hull, no glass in front of it
	static bool RainWanted() { return s_rainWet > 0 && !s_active; }

	static void Render(IDirect3DDevice9* device)
	{
		if (device->TestCooperativeLevel() != D3D_OK) {
			ReleaseDeviceResources();
			ReleaseEffect(s_thermal);
			ReleaseEffect(s_rain);
			return;
		}
		IDirect3DSurface9* bb = nullptr;
		if (FAILED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) || !bb) return;
		IDirect3DSurface9* prevRT = nullptr;
		device->GetRenderTarget(0, &prevRT);
		D3DSURFACE_DESC desc = {};
		if (SUCCEEDED(bb->GetDesc(&desc))) {
			if (RainWanted()) PaintRain(device, bb, desc);
			else Park(s_rain);
			if (s_active) PaintThermal(device, bb, prevRT, desc);
			else Park(s_thermal);
		}
		if (prevRT) device->SetRenderTarget(0, prevRT);
		Drop(prevRT);
		bb->Release();
	}

	//the rain effect takes about a tenth of a second to compile, so it is built on the first frame the
	//game draws and parked, not on the first look through wet glass
	static void WarmRain()
	{
		static bool s_warmed = false;
		if (s_warmed) return;
		IDirect3DDevice9* device = Device();
		if (!device || device->TestCooperativeLevel() != D3D_OK) return;
		s_warmed = true;
		if (!s_rain.effect && LoadEffect(device, s_rain)) Park(s_rain);
	}

	static int OnFrameRendered(unsigned site, void* self, void* a2, int a3)
	{
		s_heatCaptured = false;
		int r = s_origFrame[site](self, a2, a3);
		WatchReset();
		WarmRain();
		if (s_active || RainWanted()) {
			IDirect3DDevice9* device = Device();
			if (device) Render(device);
		}
		//nothing of this device is held between uses, a reset finds it clean
		else {
			if (s_scene || s_quad || s_state || s_heat) ReleaseDeviceResources();
			Park(s_thermal);
			Park(s_rain);
		}
		return r;
	}

	static int __fastcall Frame0(void* self, void*, void* a2, int a3) { return OnFrameRendered(0, self, a2, a3); }
	static int __fastcall Frame1(void* self, void*, void* a2, int a3) { return OnFrameRendered(1, self, a2, a3); }

	FrameHookFn SiteHook(unsigned site)
	{
		static const FrameHookFn kHooks[kFrameSiteCount] = { Frame0, Frame1 };
		return site < kFrameSiteCount ? kHooks[site] : nullptr;
	}

	void SetOriginal(unsigned site, unsigned addr)
	{
		if (site < kFrameSiteCount) s_origFrame[site] = (FrameRenderFn)addr;
	}

	static bool AnySite()
	{
		for (unsigned i = 0; i < kFrameSiteCount; i++) if (s_origFrame[i]) return true;
		return false;
	}

	bool Prepare()
	{
		if (!AnySite()) return false;
		IDirect3DDevice9* device = Device();
		if (!device) return false;
		if (s_thermal.effect) return true;
		return LoadEffect(device, s_thermal);
	}

	bool Ready()
	{
		return AnySite() && s_thermal.effect;
	}

	bool ScreenSize(unsigned* width, unsigned* height)
	{
		IDirect3DDevice9* device = Device();
		IDirect3DSurface9* bb = nullptr;
		if (!device || FAILED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) || !bb) return false;
		D3DSURFACE_DESC desc;
		bool ok = SUCCEEDED(bb->GetDesc(&desc));
		bb->Release();
		if (!ok) return false;
		*width = desc.Width;
		*height = desc.Height;
		return true;
	}

	void SetThermal(bool active, bool blackHot, float flash, float pulse)
	{
		if (active && !s_active) {
			s_loggedFrame = false;
			s_heatStatus = -1;
			s_heatRetryTick = 0;
		}
		if (!active) {
			s_heatCaptured = false;
			Drop(s_heatSurface);
			Drop(s_heat);
			s_heatDesc = {};
		}
		s_active = active;
		s_blackHot = blackHot;
		s_flash = flash;
		s_pulse = pulse;
	}

	void SetGlassRain(float wet, float seconds, float run, float air, float trail)
	{
		if (wet <= 0) s_rainShown = false;
		s_rainWet = wet;
		s_rainSeconds = seconds;
		s_rainRun = run;
		s_rainAir = air;
		s_rainTrail = trail;
	}
}
