#include "drivables/HordeHudTrace.h"
#include <cassert>
#include <cstdio>

int main()
{
	using namespace Drivables::HordeHudTrace;
	Sample sample;
	assert(!Poll(10, false, sample));
	Queue(true, 0);
	assert(Poll(0, true, sample) && sample.queued == 1 && sample.drawn == 0);
	for (unsigned i=0; i<100; ++i) {
		Geometry(8,12,24,255);
		Queue(true, 0); Render(Draw::Entered); Render(Draw::Submitted, 1920, 1080);
		assert(!Poll(0.01f, true, sample));
	}
	assert(Poll(5, true, sample) && sample.queued == 100 && sample.drawn == 100 && sample.submitted == 100);
	assert(sample.width == 1920 && sample.height == 1080 && sample.stage == Draw::Submitted);
	assert(sample.meshes == 100 && sample.emptyCounters == 0 && sample.boundaryVertices == 8
		&& sample.pickupVertices == 12 && sample.counterVertices == 24 && sample.counterAlpha == 255);
	Geometry(0,0,0,0);
	assert(Poll(5, true, sample) && sample.meshes == 1 && sample.emptyCounters == 1
		&& sample.boundaryVertices == 0 && sample.pickupVertices == 0 && sample.counterVertices == 0 && sample.counterAlpha == 0);
	Geometry(0,0,24,255);
	assert(Poll(5, true, sample) && sample.meshes == 1 && sample.emptyCounters == 0 && sample.counterVertices == 24);
	Queue(true, Loading); Render(Draw::Entered); Render(Draw::NoQueue);
	assert(Poll(5, true, sample) && sample.submitted == 0 && sample.gates == Loading && sample.stage == Draw::NoQueue);
	assert(sample.meshes == 0 && sample.emptyCounters == 0);
	Queue(true, 0);
	assert(Poll(5, true, sample) && sample.queued == 1 && sample.drawn == 0 && sample.submitted == 0);
	Render(Draw::Entered); Render(Draw::NoViewport);
	assert(Poll(5, true, sample) && sample.drawn == 1 && sample.submitted == 0 && sample.stage == Draw::NoViewport);
	Queue(true, NoGameplay | Console);
	assert(Poll(5, true, sample) && sample.gates == (NoGameplay | Console));
	Queue(false, 0); Render(Draw::Entered); Render(Draw::Submitted, 1, 1);
	assert(Poll(0, false, sample) && sample.queued == 0 && sample.drawn == 0 && sample.submitted == 0);
	assert(!Poll(100, false, sample));
	Queue(true, 0); Render(Draw::Entered); Render(Draw::Submitted, 2560, 1440);
	assert(Poll(0, true, sample) && sample.queued == 1 && sample.drawn == 1 && sample.submitted == 1);
	assert(sample.width == 2560 && sample.height == 1440);
	puts("horde hud: active/inactive, throttling, missing callback, loading/console gates, viewport failure and resumed submission passed");
}
