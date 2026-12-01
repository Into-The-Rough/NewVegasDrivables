#pragma once
#include <cstdint>
#include <vector>

//a road as two lanes either side of one centre line. along is distance on the road's forward way, across is offset to
//the right of the forward way. direction 0 drives the forward way and keeps right of the centre, direction 1 drives it
//back and keeps to the other side. nothing here touches the engine
namespace Lanes {
	constexpr float kUnitsPerMetre = 70.0f;
	constexpr float kFar = 1.0e9f;
	constexpr float kEdge = 15.0f; //kept from the road's edge
	constexpr float kLaneOffset = 100.0f; //preferred lane centre from the road's centre
	constexpr float kCentreGap = 30.0f; //kept from the centre line by a ride on its own lane
	constexpr float kPassGap = 20.0f; //between two rides meeting side by side
	constexpr float kMargin = 15.0f; //kept from a static's box
	constexpr float kStep = 25.0f; //a static lower than this above the road is driven over
	constexpr float kHeadroom = 200.0f; //a static higher than this above the road is driven under
	constexpr float kSlope = .35f; //sideways shift per unit along a ride takes round a blocker
	constexpr float kMergeGap = 800.0f; //one wide stretches closer than this are one
	constexpr float kBendChord = 200.0f; //a node's bend is the turn of the road's heading between this far behind it and this far ahead
	constexpr float kLinkShare = .25f; //of the narrower lane two centre lines may lie apart and still share tarmac
	constexpr float kClearanceFloor = .4f; //of kPassGap and kMargin a ride at full frustration still keeps
	constexpr float kVerge = 150.0f; //past the road's edge a ride at full frustration may put its body
	//past the reach the ground beside a stretch the statics shut is read, the reach growing by what is rideable less kVerge so
	//a body on the verge is still on ground read
	constexpr float kRoadsideReach = 560.0f;

	struct Point {
		float x = 0, y = 0, z = 0;
	};

	struct Node {
		Point point;
		//drivable reach left and right of the centre line, facing the forward way
		float left = 0, right = 0;
		//the carriageway's edge either side, never past the reach, negative until given, which Prepare reads as the reach
		float pavedLeft = -1, pavedRight = -1;
		float heightTolerance = 80, speedLimit = 20;
		bool passing = true;
	};

	//a stretch only one ride wide, in forward along
	struct Span {
		float begin = 0, end = 0;
	};

	struct Road {
		std::vector<Node> nodes;
		std::vector<float> along;
		float length = 0;
		//the widest ride the road admits, what the baked one wide stretches are judged by
		float trafficHalfWidth = 90;
		std::vector<Span> narrow;
		//the turn in radians of the heading from kBendChord behind each node to kBendChord ahead, clockwise positive, a right turn for the forward way
		std::vector<float> bend;
		bool ready = false;
	};

	//where along and across the road a point lies, its centre point there and the forward heading, clockwise from +y
	struct Station {
		float along = 0, across = 0;
		Point centre;
		float heading = 0, left = 0, right = 0, speedLimit = 0;
		float pavedLeft = 0, pavedRight = 0;
		bool passing = true;
	};

	//a placed static: position, clockwise yaw and its bounds box in its own frame, already scaled
	struct Footprint {
		float x = 0, y = 0, z = 0, yaw = 0;
		float minX = 0, maxX = 0, minY = 0, maxY = 0, minZ = 0, maxZ = 0;
		uint32_t ref = 0;
		//the plan outline in the static's own frame when its shape is known, else the box above stands for it
		const Point* outline = nullptr;
		uint32_t outlineCount = 0;
		//a keep-out, no thing: it stands wherever the road passes between its lowest and highest, never driven over or under
		bool keepOut = false;
	};

	enum class BlockerKind : uint8_t {
		Static,
		Vehicle,
		Learned
	};

	//what stands on the road, its forward along range and its across range, margins included
	struct Blocker {
		float begin = 0, end = 0, low = 0, high = 0;
		uint32_t ref = 0;
		BlockerKind kind = BlockerKind::Static;
	};

	//a ride's way past the blockers ahead of it: the across offset it holds and over what along range, borrowed when
	//its body crosses the centre line, closed when no gap takes it
	struct Passage {
		float begin = 0, end = 0, across = 0;
		uint32_t ref = 0;
		bool borrowed = false, closed = false;
	};

	//a ride's way through the free space ahead: its centre's across offset every step of own along from from, never
	//turning harder than kSlope, the own along of the first centre place no way reaches, and the forward along stretches
	//where its body crosses the centre line, its length included
	struct Path {
		uint8_t direction = 0;
		float from = 0, step = 50;
		std::vector<float> lateral;
		float closed = kFar;
		uint32_t closedRef = 0;
		std::vector<Span> borrowed;
	};

	//a stretch where a later road runs on the same tarmac as an earlier one, parallel or the other way. the primary road
	//arbitrates it, the secondary road's rides take part there through aliases on the primary
	struct Link {
		uint32_t secondary = 0, primary = 0;
		//the secondary road's along range the two share
		float begin = 0, end = 0;
		bool reversed = false;
		//samples along the secondary road: the primary's along there and the secondary's centre across the primary
		std::vector<float> at, along, offset;
	};

	//fills along, length and narrow from nodes, nullptr when the road is usable or why not
	const char* Prepare(Road& road);
	//7 columns x y z halfWidth heightTolerance speed passing, 8 columns x y z left right heightTolerance speed passing, or 10
	//columns, the 8 then pavedLeft pavedRight
	bool Parse(const char* text, Road& road);
	Station At(const Road& road, float along);
	//the road's own turn at a forward along, radians of heading from kBendChord behind to kBendChord ahead, clockwise positive
	float Bend(const Road& road, float along);
	Point Place(const Road& road, float along, float across);
	//a ride's own along runs from where its way starts
	float Own(const Road& road, uint8_t direction, float along);
	float Forward(const Road& road, uint8_t direction, float own);
	//the across offset of a ride's lane centre, keeping right of its way and inside the road. where two lanes of the
	//road's trafficHalfWidth fit, both ways keep to their side of one divider placed so each has room
	float Lane(const Road& road, float along, uint8_t direction, float halfWidth);
	//where a pose lies on the road, searched only within window of hint, so a hairpin's other leg is never taken, places far
	//from the hint costing more so along stays continuous at a sharp corner, then settled onto the averaged centre line.
	//false when no node in the window is near enough
	bool Locate(const Road& road, Point at, float hint, float window, Station& out);
	//how far inside the road's edges a point lies, negative outside, by the raw segments near hint, cheap enough for many
	//samples a frame. -kFar when nothing in the window
	float Clearance(const Road& road, Point at, float hint, float window);
	//the nearest place on the whole road whose heading agrees with heading, for a ride first seen
	bool Find(const Road& road, Point at, float heading, float reach, Station& out, uint8_t& direction);
	//the statics' boxes on the road, those under the wheels or overhead left out, overlapping ones joined
	void Project(const Road& road, const Footprint* prints, uint32_t count, std::vector<Blocker>& out);
	constexpr uint32_t kKeepOutSides = 8;
	//a keep-out disc as a footprint to project: the polygon round the disc in plan, standing within height of its centre
	//above and below. outline takes kKeepOutSides points and must outlive the projection
	void KeepOut(Point centre, float radius, float height, uint32_t ref, Point* outline, Footprint& out);
	//a ride's passages past the blockers in its own along window, in the order it meets them, read off its path: where it
	//borrows, where it shifts on its own side and where it is closed
	void Passages(const Road& road, const std::vector<Blocker>& blockers, uint8_t direction, float halfWidth, float fromOwn,
		float toOwn, std::vector<Passage>& out);
	//a ride's path over its own along window, at being its own along now: blockers its body is already beside or past never
	//close the way, those ahead are passed on the side the way can reach while preferring its lane and its own side
	void Plot(const Road& road, const std::vector<Blocker>& blockers, uint8_t direction, float halfWidth, float front, float rear, float fromOwn,
		float toOwn, float at, Path& out);

	//the free space across a road both ways share, every step of forward along: where both ways' bodies fit side by side
	//each keeps its side of a divider, eased along at kSlope, and the stretches too narrow for that are single file
	struct SharedSpace {
		float step = 50;
		//per place: whether both fit, the lowest across a forward way body may reach and the highest a back way body may
		std::vector<uint8_t> two;
		std::vector<float> side0, side1;
		std::vector<Span> single;
		//per single file stretch, bit 1 << way set for each way whose lane cannot be kept there
		std::vector<uint8_t> need;
	};
	//what a ride keeps from others, statics and the road's edge at a frustration of 0 to 1
	struct Clearances {
		float passGap = kPassGap, shrink = 0, edge = kEdge;
	};
	Clearances Relief(float frustration);
	//halfWidth per way is the widest ride driving it, frustration the most any ride on the road has
	void Share(const Road& road, const std::vector<Blocker>& blockers, const float halfWidth[2], float frustration, SharedSpace& out);
	//the same way kept to its side of the divider where both ways fit, with the clearances its frustration leaves it
	void Plot(const Road& road, const std::vector<Blocker>& blockers, uint8_t direction, float halfWidth, float front, float rear, float fromOwn,
		float toOwn, float at, Path& out, const SharedSpace* divider, float frustration);
	//a caller's line, forward across at every step of own along from from: where the body runs off the line it steers to, and the
	//line it holds where nothing is in the way
	struct Guide {
		float from = 0, step = 50;
		const float* offset = nullptr;
		const float* prefer = nullptr;
		uint32_t count = 0;
	};
	//the same starting from across now at own along at, where that is clear of every blocker. with a guide the path is the line
	//steered to, every blocker, edge and divider kept from the body running off it, and it holds the guide's line, not the lane
	void Plot(const Road& road, const std::vector<Blocker>& blockers, uint8_t direction, float halfWidth, float front, float rear, float fromOwn,
		float toOwn, float at, Path& out, const SharedSpace* divider, float frustration, float now, const Guide* guide = nullptr);
	//the across offset of a ride's path at own, its lane where the path does not reach
	float Lateral(const Road& road, uint8_t direction, float halfWidth, const Path& path, float own);
	//the across offset a ride's lane eases toward a passage's offset at kSlope and back after it, passages on either side
	//blended so the offset never steps
	float Lateral(const Road& road, uint8_t direction, float halfWidth, const std::vector<Passage>& passages, float own);
	//rideable ground read beside a stretch of road every step of forward along from begin: how far past the reach on each
	//side the reach may grow there, 0 where nothing beside it was found
	struct Roadside {
		float begin = 0, step = 70;
		std::vector<float> left, right;
	};
	//the road with its reach grown by the ground beside it, its centre line and paved edges as they were, a node added at every
	//reading and a step either side, where the reach grows from the plain road's. nullptr when usable or why not
	const char* Widen(const Road& road, const Roadside* beside, uint32_t count, Road& out);
	//the shared stretches between every pair of prepared roads, the later road of each pair linked onto the earlier, for
	//load time: centre lines within max(60, kLinkShare of the narrower lane), headings within 20 degrees either way, runs
	//of at least 400 units
	void Links(const Road* roads, uint32_t count, std::vector<Link>& out);
	//the primary road's along and across for a place on the secondary, false outside the link
	bool ToPrimary(const Link& link, float along, float across, float& primaryAlong, float& primaryAcross);
	//the secondary road's along and across for a place on the primary, false outside the link
	bool ToSecondary(const Link& link, float along, float across, float& secondaryAlong, float& secondaryAcross);
}
