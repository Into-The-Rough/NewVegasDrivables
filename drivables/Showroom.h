#pragma once

struct ImDrawList;
class NiAVObject;

namespace Drivables::Showroom
{
	//queues a live engine render of the form's model into the rect, false when it has no usable model
	bool Draw(ImDrawList* draw, float x0, float y0, float x1, float y1, UInt32 formID);
	//takes the scene out of the menu scene graph when nothing rendered it this frame
	void EndFrame();
	void Update();
	//the display copy of the form's model while it is the one built, for hanging more on it
	NiAVObject* Model(UInt32 formID);
	//manual turn holds the auto spin for a moment, zoom steps scale the camera distance
	void Turn(float radians);
	void Zoom(float steps);
	//out of the menu scene graph, the built scene and loaded models stay for the next open
	void Hide();
	void Release();
}
