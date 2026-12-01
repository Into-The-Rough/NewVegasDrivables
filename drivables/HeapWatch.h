#pragma once

namespace Drivables::HeapWatch
{
	//walks the game heaps a slice per frame and reports each block header that breaks the chain, once
	void Update();
	//the plugin is about to remove this reference: the heaps are walked whole now, and again over the frames after it is destroyed
	void Expect(unsigned refID);
	//a reference is being destroyed, on whatever thread
	void Destroyed(unsigned refID);
}
