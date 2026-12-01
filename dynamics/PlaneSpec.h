#pragma once

namespace PlaneSpec
{
	constexpr unsigned kMaxEngines = 4;
	constexpr unsigned kWheels = 3;
	//the scene lookups run every frame, so the node names are authored rather than formatted
	constexpr const char* kGearNodes[kWheels] = {"PlaneGear0", "PlaneGear1", "PlaneGear2"};
	constexpr const char* kSteerNodes[kWheels] = {"PlaneSteer0", "PlaneSteer1", "PlaneSteer2"};
	constexpr const char* kWheelNodes[kWheels] = {"PlaneWheel0", "PlaneWheel1", "PlaneWheel2"};
	struct EngineNodes { const char *prop, *blade, *blur, *smoke; };
	inline constexpr EngineNodes kTwinNodes[kMaxEngines] = {
		{"PlanePropL", "PlaneBladeL", "PlaneBlurL", "PlaneSmokeL"},
		{"PlanePropR", "PlaneBladeR", "PlaneBlurR", "PlaneSmokeR"},
		{}, {}};
	inline constexpr EngineNodes kHeavyNodes[kMaxEngines] = {
		{"PlaneProp0", "PlaneBlade0", "PlaneBlur0", "PlaneSmoke0"},
		{"PlaneProp1", "PlaneBlade1", "PlaneBlur1", "PlaneSmoke1"},
		{"PlaneProp2", "PlaneBlade2", "PlaneBlur2", "PlaneSmoke2"},
		{"PlaneProp3", "PlaneBlade3", "PlaneBlur3", "PlaneSmoke3"}};
	inline constexpr EngineNodes kSingleNodes[kMaxEngines] = {
		{"PlaneProp0", "PlaneBlade0", "PlaneBlur0", "PlaneSmoke0"}, {}, {}, {}};
	inline constexpr const char* kTwinNames[] = {"Left engine", "Right engine"};
	inline constexpr const char* kHeavyNames[] = {"Number one engine", "Number two engine", "Number three engine", "Number four engine"};
	inline constexpr const char* kSingleNames[] = {"The engine"};
	//a box in the authored rig, y bounds measured out from the centreline on either side
	struct Zone { float x[2], y[2], z[2]; };
	struct Wheel {
		float x, y, z;	//contact-patch centre in the authored rig, game units
		float radius;
		float rest;	//PlaneSteer local z with the oleo fully extended
		float pivot[3];	//PlaneGear node, the leg's retraction hinge
		float fold[3];	//euler multipliers applied to the leg as it retracts
	};
	struct Aircraft {
		unsigned profile;	//hull base form id, low 24 bits
		float mass;	//kg, must match the authored rigid body
		float wingArea;	//m^2
		float dragBase;	//parasitic drag coefficient at zero lift
		float thrust;	//N with every engine at full power and zero airspeed
		float shaftPower;	//W of propeller power, 0 holds thrust flat with airspeed
		float inertia[3];	//kg m^2 roll/pitch/yaw, must match the authored tensor
		unsigned ownInertia;	//1 writes that tensor over whatever the engine built the hull with
		float agility;	//control-response scale, 1 is a light twin
		unsigned engines;
		float engineY[kMaxEngines];	//nacelle offsets, game units, left positive
		const EngineNodes* nodes;	//propeller, blade, blur and smoke node per engine
		float propSpin[kMaxEngines];
		float propRate;	//rad/s of visible propeller spin at full spool
		Wheel wheel[kWheels];	//nose first, then left and right main
		float centreX, centreZ;	//centre of mass, game units, must match the authored body
		float gearTravel;	//oleo travel, game units
		float gearBite;	//how far below a wheel the ground may be and still lift it, game units
		float gearSeconds;	//time for the gear to run out or up
		float rotate;	//m/s where the nose comes up
		float flapExtend, flapRetract;	//m/s bounds of the automatic flap schedule
		float approach;	//m/s over the threshold
		float approachHigh, approachLow, approachBand;	//m/s window the landing assist works in
		float cruiseMin;	//m/s below which the cruise hold refuses
		float trailStart, trailBand;	//m/s wingtip vapour ramp
		float passStart, passBand;	//m/s ground-effect dust ramp
		float feelStart, feelBand;	//m/s airframe wind and strain ramp
		float dialSpeed, dialHeight, dialClimb;	//instrument full-scale, speed units, metres, m/s
		bool dialKnots=false;
		float rollRate = 0, pitchRate = 0; //rad/s for automatic turn-back and manual aerobatics
		float pathFollow=0;	//1/s the flight path turns toward the nose under the rate law, 0 leaves it to lift
		bool fixedGear=false;
		Zone wings{}, nacelles{}, dents{};	//where hits damage a wing, an engine, and dent the skin
		float dentRadius=72, toughness=1;
		bool wingLoss=false;	//detached-wing artwork and collision variants exist
		const char* const* engineNames=kTwinNames;
		bool stunts = false; //manual aerobatic controls and double-tapped rolls, loops or Immelmanns
		float springThrottle=-1;	//airborne throttle with neither key held, below 0 a lever that stays put
		constexpr bool ManualRate() const { return stunts && rollRate > 0; }
	};
	inline bool Inside(const Zone& zone, float x, float y, float z)
	{
		float side = y < 0 ? -y : y;
		return x >= zone.x[0] && x <= zone.x[1] && side >= zone.y[0] && side <= zone.y[1] && z >= zone.z[0] && z <= zone.z[1];
	}

	inline constexpr Aircraft kSmallPlane = {
		0x000C1B, 1800, 24, .045f, 7800, 0, {36000, 24000, 57000}, 0, 1,
		2, {110, -110, 0, 0}, kTwinNodes, {1, -1, 0, 0}, 200,
		{{264.36f, -1.79f, 22.23f, 21, 22.23f - 116, {244, -2, 116}, {0, 1, 0}},
		 {29.36f, 152.19f, 21.86f, 21, 21.86f - 92, {25, 151.8f, 92}, {-1, 0, 0}},
		 {29.36f, -150.35f, 21.86f, 21, 21.86f - 92, {25, -150.4f, 92}, {1, 0, 0}}},
		80, 105, 14, 45, 3,
		29, 38, 43,
		38, 42, 14, 12,
		27,
		16, 12, 12, 22, 8, 30,
		180, 500, 10, true,
		4.0f, 1.2f, 2.5f, false,
		{{-120, 210}, {165, 550}, {65, 170}}, {{-100, 205}, {60, 160}, {65, 185}}, {{-390, 380}, {0, 535}, {65, 260}},
		72, 1, true, kTwinNames};

	//nacelles are numbered outboard-in from the left, the way a crew calls them
	inline constexpr Aircraft kB29 = {
		0x000C39, 33000, 155, .026f, 230000, 10000000, {5000000, 4500000, 9000000}, 1, .12f,
		4, {789.79f, 349.79f, -349.79f, -789.79f}, kHeavyNodes, {-1, -1, -1, -1}, 90,
		{{760.40f, 0, 35.61f, 35.61f, 35.61f - 171.82f, {733, 0, 171.82f}, {0, 1, 0}},
		 {-93.51f, 349.79f, 58.58f, 58.58f, 58.58f - 167.49f, {-133.2f, 349.79f, 167.49f}, {0, -1, 0}},
		 {-93.51f, -349.79f, 58.58f, 58.58f, 58.58f - 167.49f, {-133.2f, -349.79f, 167.49f}, {0, -1, 0}}},
		0, 170, 24, 140, 5,
		47, 65, 72,
		58, 64, 30, 16,
		55,
		40, 25, 30, 40, 20, 60,
		300, 3000, 15, false,
		0, 0, 0, false,
		{{-360, 170}, {170, 1800}, {130, 360}}, {{60, 345}, {250, 900}, {110, 350}}, {{-1600, 860}, {0, 1800}, {100, 400}},
		110, 2.6f, false, kHeavyNames};

	//single-engine tail-dragger stunt biplane: the tail wheel is wheel 0 and steers the other way.
	//the two wings interfere, so the lift area is about 80% of the 28.2 m^2 planform
	inline constexpr Aircraft kBiplane = {
		0x000CCC, 900, 23, .040f, 5000, 0, {1278.6f, 2324.5f, 2975.4f}, 1, 1.4f,
		1, {0, 0, 0, 0}, kSingleNodes, {1, 0, 0, 0}, 200,
		{{-133.29f, 0, 59.34f, 14.24f, -30.145f, {-133.29f, 0, 89.49f}, {0, 0, 0}},
		 {286.61f, 63.48f, 25.92f, 26.08f, -47.641f, {270.94f, 21.08f, 73.56f}, {0, 0, 0}},
		 {286.61f, -63.48f, 25.92f, 26.08f, -47.632f, {270.72f, -21.10f, 73.55f}, {0, 0, 0}}},
		207.21f, 116.94f, 8, 45, 3,
		24, 0, 0,
		30, 33, 11, 10,
		22,
		14, 10, 10, 18, 7, 25,
		140, 500, 10, true,
		5.0f, 1.6f, 2.5f, true,
		{{100, 260}, {40, 300}, {20, 220}}, {{240, 365}, {0, 50}, {60, 165}}, {{-337, 361}, {0, 298}, {0, 218}},
		60, 1, false, kSingleNames, true, .75f};

	inline constexpr EngineNodes kJetNodes[] = {{"PlaneProp0", "PlaneBlade0", "PlaneBlur0", "PlaneSmoke0"}};
	inline constexpr const char* kJetNames[] = {"jet engine"};
	inline constexpr Aircraft kFighterJet = {
		0x000DA0, 5200, 25, .027f, 42000, 0, {18000, 35000, 45000}, 1, .8f,
		1, {0, 0, 0, 0}, kJetNodes, {0, 0, 0, 0}, 0,
		{{220.8f, 0, 22.4f, 22.4f, 22.4f-105, {220.8f, 0, 105}, {0, 1, 0}},
		 {-31.7f, 108.6f, 24, 24, 24-100, {-31.7f, 108.6f, 100}, {-1, 0, 0}},
		 {-31.7f, -108.6f, 24, 24, 24-100, {-31.7f, -108.6f, 100}, {1, 0, 0}}},
		5, 120, 10, 70, 3,
		43, 53, 60,
		50, 57, 20, 14,
		48,
		35, 25, 25, 40, 15, 50,
		300, 3000, 15, false,
		3.5f, 1.2f, 2.5f, false,
		{{-170, 80}, {65, 470}, {45, 150}}, {{-380, 40}, {0, 65}, {70, 175}}, {{-450, 360}, {0, 465}, {40, 305}},
		65, 1.6f, false, kJetNames};

	inline constexpr const Aircraft* kAll[] = {&kSmallPlane, &kB29, &kBiplane, &kFighterJet};

	inline const Aircraft* Find(unsigned profile)
	{
		for (const Aircraft* spec : kAll) if (profile == spec->profile) return spec;
		return nullptr;
	}
}
