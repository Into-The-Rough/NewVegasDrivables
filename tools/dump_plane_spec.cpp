//prints an aircraft record as json so the offline checks read exactly what the runtime compiles
#include "../dynamics/PlaneSpec.h"
#include <cstdio>
#include <cstring>

static void Dump(const PlaneSpec::Aircraft& a)
{
	std::printf("{\"profile\":%u,\"mass\":%g,\"wingArea\":%g,\"dragBase\":%g,\"thrust\":%g,"
		"\"shaftPower\":%g,\"agility\":%g,\"engines\":%u,\"propRate\":%g,"
		"\"centreX\":%g,\"centreZ\":%g,\"gearTravel\":%g,\"gearSeconds\":%g,"
		"\"rotate\":%g,\"flapExtend\":%g,\"flapRetract\":%g,\"approach\":%g,"
		"\"gearBite\":%g,\"ownInertia\":%u,"
		"\"approachHigh\":%g,\"approachLow\":%g,\"approachBand\":%g,\"cruiseMin\":%g,"
		"\"dialSpeed\":%g,\"dialHeight\":%g,\"dialClimb\":%g",
		a.profile, a.mass, a.wingArea, a.dragBase, a.thrust, a.shaftPower, a.agility,
		a.engines, a.propRate, a.centreX, a.centreZ, a.gearTravel, a.gearSeconds,
		a.rotate, a.flapExtend, a.flapRetract, a.approach, a.gearBite, a.ownInertia, a.approachHigh, a.approachLow,
		a.approachBand, a.cruiseMin, a.dialSpeed, a.dialHeight, a.dialClimb);
	std::printf(",\"inertia\":[%g,%g,%g]", a.inertia[0], a.inertia[1], a.inertia[2]);
	std::printf(",\"engineY\":[");
	for (unsigned i = 0; i < a.engines; ++i) std::printf("%s%g", i ? "," : "", a.engineY[i]);
	std::printf("],\"propSpin\":[");
	for (unsigned i = 0; i < a.engines; ++i) std::printf("%s%g", i ? "," : "", a.propSpin[i]);
	std::printf("],\"nodes\":[");
	for (unsigned i = 0; i < a.engines; ++i)
		std::printf("%s[\"%s\",\"%s\",\"%s\",\"%s\"]", i ? "," : "",
			a.nodes[i].prop, a.nodes[i].blade, a.nodes[i].blur, a.nodes[i].smoke);
	std::printf("],\"wheels\":[");
	for (unsigned i = 0; i < PlaneSpec::kWheels; ++i) {
		const auto& w = a.wheel[i];
		std::printf("%s{\"x\":%g,\"y\":%g,\"z\":%g,\"radius\":%g,\"rest\":%g,"
			"\"pivot\":[%g,%g,%g],\"fold\":[%g,%g,%g]}", i ? "," : "",
			w.x, w.y, w.z, w.radius, w.rest,
			w.pivot[0], w.pivot[1], w.pivot[2], w.fold[0], w.fold[1], w.fold[2]);
	}
	std::printf("]}");
}

int main(int argc, char** argv)
{
	const auto& a = argc > 1 && !std::strcmp(argv[1], "b29")
		? PlaneSpec::kB29 : PlaneSpec::kSmallPlane;
	Dump(a);
	std::putchar('\n');
	return 0;
}
