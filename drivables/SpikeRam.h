#pragma once

class Actor;
class TESObjectREFR;
struct NiVector3;
namespace Drivables {
	struct Config;
}

//what a spiked car does to the people it rams: the spikes wound and maim, a kill takes limbs off
namespace Drivables::SpikeRam {
	//one metre per second, the top of the late boarding window
	constexpr float kMinSpeed = 70.0f;

	//a vehicle has just knocked this actor down, spikes on its leading end go in
	void Struck(TESObjectREFR* vehicle, Actor* victim);
	//a spiked hub passing at speed cuts down whoever stands within reach of it, true when it found someone
	bool Swipe(TESObjectREFR* vehicle, const Config& config, const NiVector3& hub, const NiVector3& outward, float reach, float speed);
	//a turning blade on the car's nose cuts whoever its edge reaches above boarding speed, true when it found someone
	bool Cut(TESObjectREFR* vehicle, const Config& config, const NiVector3& from, const NiVector3& ahead, float reach, float speed);
	void Update(float dt);
	//development watch: logs when the physics world's open-operation count is off zero on the main thread, named by the pass that just ran
	void Watch(const char* pass);
	void Reset();
}
