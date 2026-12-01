#pragma once

namespace Drivables::RepconnArenaRace
{
	constexpr unsigned kWorld=0x250801, kFirstKart=0x000D00, kColours=8;
	constexpr float kGridRow=400, kGridBack=500, kGridLane=165;

	template<class Request, class Resolve> bool Defaults(Request& request, Resolve resolve)
	{
		unsigned karts[kColours]{};
		bool ridingKart=false;
		for (unsigned i=0;i<kColours;++i) {
			karts[i] = resolve("New Vegas Drivables.esm", kFirstKart + i);
			if (!karts[i]) return false;
			if (request.playerBase==karts[i]) ridingKart=true;
		}
		if (!ridingKart) request.playerBase=karts[0];
		request.setup=true; request.laps=3; request.opponents=7;
		request.obstacles=request.raiders=0; request.count=0;
		for (auto kart:karts) if (kart!=request.playerBase) request.vehicles[request.count++]=kart;
		return true;
	}
}
