#include <d3dx9.h>
#include "drivables/FoliageClipDevice.h"
#include "drivables/RenderDevice.h"
#include "drivables/Log.h"
#include <atomic>
#include <cmath>
#include <cstring>

namespace Drivables::FoliageClip::DeviceApi
{
	static std::atomic_uint s_draws{0}, s_skipped{0}, s_failures{0};
	static std::atomic_bool s_healthy{false};
	static IDirect3DDevice9* Device() { return (IDirect3DDevice9*)GetRenderDevice(); }
	static bool Check(HRESULT hr)
	{
		if (SUCCEEDED(hr)) return true;
		++s_failures; s_healthy=false; return false;
	}
	bool Init()
	{
		auto device=Device(); D3DCAPS9 caps{};
		if (!device || FAILED(device->GetDeviceCaps(&caps)) || caps.MaxUserClipPlanes<FoliageClipMask::kPlanes) {
			Log("foliageclip: six hardware clip planes unavailable"); return false;
		}
		s_healthy=true;
		return true;
	}
	struct Restore {
		IDirect3DDevice9* device;
		DWORD enabled;
		float planes[FoliageClipMask::kPlanes][4];
		~Restore() {
			for (unsigned i=0;i<FoliageClipMask::kPlanes;++i) Check(device->SetClipPlane(i,planes[i]));
			Check(device->SetRenderState(D3DRS_CLIPPLANEENABLE,enabled));
		}
	};
	bool Render(const float* viewProjection, const float* origin, const FoliageClipMask::Box& box, DrawFn draw, void* context)
	{
		auto device=Device();
		if (!device || !s_healthy) return false;
		DWORD enabled=0;
		if (!Check(device->GetRenderState(D3DRS_CLIPPLANEENABLE,&enabled))) return false;
		//leave reflection/portal clipping to its owner
		if (enabled) { ++s_skipped; return false; }
		D3DXMATRIX matrix, inverse, inverseTranspose;
		std::memcpy(&matrix,viewProjection,sizeof(matrix));
		if (!D3DXMatrixInverse(&inverse,nullptr,&matrix)) { ++s_skipped; return false; }
		D3DXMatrixTranspose(&inverseTranspose,&inverse);
		D3DXPLANE planes[FoliageClipMask::kPlanes];
		float original[FoliageClipMask::kPlanes][4];
		for (unsigned i=0;i<FoliageClipMask::kPlanes;++i) {
			const auto& p=box.planes[i];
			//native model matrices subtract the current render origin before view/projection
			D3DXPLANE relative(p[0],p[1],p[2],p[3]+p[0]*origin[0]+p[1]*origin[1]+p[2]*origin[2]);
			D3DXPlaneTransform(&planes[i],&relative,&inverseTranspose);
			for (unsigned j=0;j<4;++j) if (!std::isfinite(((float*)&planes[i])[j])) { ++s_skipped; return false; }
			if (!Check(device->GetClipPlane(i,original[i]))) return false;
		}
		Restore restore{device,enabled};
		std::memcpy(restore.planes,original,sizeof(original));
		//partition the exterior into six disjoint regions; never draw the box interior
		for (unsigned i=0;i<FoliageClipMask::kPlanes;++i) {
			D3DXPLANE outside=-planes[i];
			if (!Check(device->SetClipPlane(i,(float*)&outside))
				|| !Check(device->SetRenderState(D3DRS_CLIPPLANEENABLE,(1u<<(i+1))-1))) return true;
			if (!draw(context)) return true;
			if (!Check(device->SetClipPlane(i,(float*)&planes[i]))) return true;
		}
		++s_draws;
		return true;
	}
	void Unclipped(DrawFn draw, void* context)
	{
		auto device=Device(); DWORD enabled=0;
		if (!device || !Check(device->GetRenderState(D3DRS_CLIPPLANEENABLE,&enabled))) return;
		if (!Check(device->SetRenderState(D3DRS_CLIPPLANEENABLE,0))) return;
		draw(context);
		Check(device->SetRenderState(D3DRS_CLIPPLANEENABLE,enabled));
	}
	void ReadCounters(unsigned& draws, unsigned& skipped, unsigned& failures)
	{
		draws=s_draws.exchange(0); skipped=s_skipped.exchange(0); failures=s_failures.exchange(0);
	}
}
