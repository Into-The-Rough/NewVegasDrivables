#pragma once
#include "VehicleReference.h"

class TESObjectREFR;

namespace Drivables::ScrapyardCrusherFx {
	//the bed centre at bed height and the turn from the press's axes to the world's
	struct Site {
		float x, y, bed, cosine, sine;
		VehicleReference frame;
	};

	void Warn(const Site& site);
	void Lower(const Site& site);
	void Reach(const Site& site, TESObjectREFR* vehicle);
	void Crunch(const Site& site, float head);
	void Bottom(const Site& site, float head);
	void Lift(const Site& site, float head);
	//strain runs from 0 with the lid free to 1 with it hard on the load
	void Update(const Site& site, float dt, float strain);
	void Stop(TESObjectREFR* frame);
}
