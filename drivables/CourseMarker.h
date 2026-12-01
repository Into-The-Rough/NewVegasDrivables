#pragma once

struct NiVector3;

//the gate a running hoop course or pylon lap wants next, drawn as a hud symbol and pinned to the
//screen edge while it is off screen
namespace Drivables::CourseMarker
{
	//point in game units, label beside the symbol
	void Show(const NiVector3& point, const char* label);
	void Hide();
	void Reset();
}
