#pragma once

struct ImDrawList;
struct ImVec2;

namespace Lanes {
	struct Road;
}

//developer view of what each rider on a road means to do: its controller sends its picture each time it drives, the overlay projects the last one sent
namespace Drivables::TrafficDraw {
	enum class Tone : unsigned char {
		Road,
		Aim,
		Chosen,
		Clear,
		Blocked,
		Untried,
		Way
	};

	struct At {
		float x, y, z;

		template<class T>
		At(const T& p) : x(p.x), y(p.y), z(p.z) {}

		At(float px, float py, float pz) : x(px), y(py), z(pz) {}
	};

	bool Enabled();
	void Enable(bool on);
	//starts this ride's picture afresh, what follows is added to it
	void Begin(unsigned vehicle);
	void Line(At a, At b, Tone tone);
	void Mark(At at, Tone tone, const char* text);
	//a mark on what stands in its way, named by its base's editor id
	void Blocker(At at, unsigned ref);
	//the line of text over the ride
	void Say(At at, const char* format, ...);
	//the road's centre line from behind an own along to ahead of it
	void Centre(const Lanes::Road& road, unsigned char direction, float own, float behind, float ahead);
	void Draw(ImDrawList* draw, const ImVec2& display);
	void Reset();
}
