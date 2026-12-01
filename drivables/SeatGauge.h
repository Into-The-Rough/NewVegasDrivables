#pragma once

struct ImDrawList;
struct ImVec2;

//what a passenger is shown of the ride it sits in: the hull's health and the seat's gun
namespace Drivables::SeatGauge {
	//the hull share below which the reading stands out
	constexpr float kLow = 0.4f;
	//once a frame while seated, hull below zero for a ride with no hull health
	void Show(float hull, const char* gun);
	void Hide();
	bool Visible();
	void Draw(ImDrawList* draw, const ImVec2& display);
}
