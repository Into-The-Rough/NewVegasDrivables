#pragma once

namespace Drivables::HordeDiagnostics {
	//lifecycle calls stay on the main thread, suppress may run on any thread
	void SetActive(bool active);
	bool Suppress(const char* format);
	void Update(float dt);
	void Reset();
}
