#include "dynamics/CarRaceNavigation.h"
#include <cstdio>
#include <cstring>
#include <cassert>
using namespace RaceCore;
namespace Nav=CarRaceNavigation;
static Track track;
static Car blocker;
//native stub: only the stalled hull exists, reported as placed scenery with its own id
static Nav::Hit Query(void*,const Nav::Path& p,unsigned)
{
    for (unsigned n=1;n<=p.count;++n)
        if (!RouteSweepClear(p.poses[n],blocker,p.poses[n-1],blocker,0))
            return {p.distances[n-1],blocker.id,PathStop::World,true};
    return {p.length,0,PathStop::Clear,true};
}
static void CheckLaneGuards(const Car& car)
{
	const float limit = track.halfWidth - std::hypot(car.halfWidth, car.halfLength) - Nav::kRailTrackingMargin;
	struct Scenario {
		Nav::Hit obstruction;
		bool triedEdge = false;
	};
	for (Nav::Hit hit : {Nav::Hit{500, blocker.id, PathStop::World, true},
		Nav::Hit{500, blocker.id, PathStop::World, false},
		Nav::Hit{500, blocker.id, PathStop::Vehicle, true},
		Nav::Hit{500, 0, PathStop::World, true}}) {
		Scenario scenario{hit};
		Nav::Access a;
		a.ready = a.plan = a.priority = true;
		a.context = &scenario;
		a.query = [](void* context, const Nav::Path& path, unsigned) {
			auto& test = *static_cast<Scenario*>(context);
			if (std::fabs(path.lane) <= path.poses[0].halfWidth) return test.obstruction;
			test.triedEdge = true;
			return Nav::Hit{path.length * .9f, 0, PathStop::Unknown, false};
		};
		Nav::State state;
		Driver driver;
		Nav::Drive(track, state, driver, car, nullptr, 0, .02f, a);
		assert(scenario.triedEdge == (hit.complete && hit.id && hit.stop == PathStop::World));
		assert(std::fabs(state.path.lane) <= limit);
	}
}

static Track Load(const char* path)
{
    Track t{};
	FILE* f = fopen(path, "r");
	assert(f);
	char line[512];
	unsigned n = 0, e = 0;
    while (fgets(line,sizeof line,f)) { float a,b,c;
        if (sscanf(line,"track %u %f %f",&e,&t.length,&t.halfWidth)==3) continue;
        if (sscanf(line,"point %f %f %f",&a,&b,&c)==3 && n<kMaxPoints) t.points[n++]={a,b,c}; }
    fclose(f);
	assert(n && n == e);
	t.count = n;
	return t;
}
int main(int argc,char** argv)
{
    assert(argc==2); track=Load(argv[1]);
    BuildLine(track);
    //the real stalled hull: lateral -140, 153.7 x 215.4 half extents
    Sample bs=At(track,2600); Point across{bs.forward.y,-bs.forward.x,0};
    blocker.p=bs.p+across*-140; blocker.heading=std::atan2(bs.forward.x,bs.forward.y);
    blocker.halfWidth=153.7f; blocker.halfLength=215.4f; blocker.present=true; blocker.id=0x2623; blocker.speed=0;

    Sample s=RacingAt(track,0);
    Car car; car.p=s.p; car.distance=0; car.lateral=s.lateral;
    car.heading=std::atan2(s.forward.x,s.forward.y); car.speed=12; car.present=true; car.id=1;
    car.topSpeed=33.04f; car.braking=5; car.wheelbase=210; car.steerLock=.42f;
    car.halfWidth=93; car.halfLength=190.2f; car.cornerAcceleration=7.65f;
	CheckLaneGuards(car);
    Nav::State state; Driver driver; float dt=.02f, rack=0; bool hit=false;
    for (float t=0;t<25;t+=dt) {
        Nav::Access a; a.query=Query; a.ready=a.plan=a.priority=true; a.time=t; a.mass=1200; a.driveForce=3600;
        Command cmd=Nav::Drive(track,state,driver,car,nullptr,0,dt,a);
        float wanted=cmd.steer*car.steerLock;
        rack+=Clamp(wanted-rack,-.75f*dt,.75f*dt);
        car.speed+=(cmd.throttle-cmd.reverse)*5*dt;
        car.speed-=(car.speed>0?1:-1)*(std::min)(std::fabs(car.speed),cmd.brake*5*dt);
        car=ArcStep(car,rack,car.speed*kUnits*dt); car.rack=rack;
        auto p=Project(track,car.p,car.distance); car.distance=p.distance; car.lateral=p.lateral;
		float yaw = Angle(car.heading - std::atan2(p.forward.x, p.forward.y));
		float width = std::fabs(std::cos(yaw)) * car.halfWidth + std::fabs(std::sin(yaw)) * car.halfLength;
		assert(std::fabs(car.lateral) + width <= track.halfWidth);
        if (BodyGap(car,blocker)<-8) hit=true;
        if (std::fmod(t,2.5f)<dt)
            printf("t %5.1f dist %6.0f lat %7.1f speed %6.2f lane %7.1f passID %04X room %6.0f\n",
                t,car.distance,car.lateral,car.speed,state.path.lane,state.passID,state.room);
    }
    printf("stalled obstacle: hit %u final distance %.0f, blocker at 2600\n",hit,car.distance);
    //it cannot be pushed, so the only way past an immovable hull on the line is around it
    assert(!hit);
    assert(car.distance>20000);
    puts("PASS an immovable stalled car on the racing line is passed, not driven into");
    //mid hairpin with the wheels at full lock: the arc under the car is not a reason to crawl
    Sample mid=RacingAt(track,2600+1600);
    Car turning; turning.p=mid.p; turning.distance=mid.distance; turning.lateral=mid.lateral;
    turning.heading=std::atan2(mid.forward.x,mid.forward.y); turning.speed=9; turning.present=true; turning.id=1;
    turning.topSpeed=33.04f; turning.braking=5; turning.wheelbase=210; turning.steerLock=.33f; turning.rack=.35f;
    turning.halfWidth=93; turning.halfLength=190.2f; turning.cornerAcceleration=9.56f;
    Nav::State locked; Driver lockedDriver; Nav::Access lockedAccess; lockedAccess.query=Query;
    lockedAccess.ready=lockedAccess.plan=lockedAccess.priority=true; lockedAccess.mass=1200; lockedAccess.driveForce=3600;
    Command locked_cmd=Nav::Drive(track,locked,lockedDriver,turning,nullptr,0,.02f,lockedAccess);
    printf("full lock mid hairpin: corner cap %.1f target %.1f pace %.1f\n",locked.corner,locked.target,locked.pace);
    assert(locked.corner>14 && locked.target>13);
    //flat out with nothing in the way is what the boost is for, a hull a few lengths ahead is not nothing
    Sample flat=RacingAt(track,6000); Car sprinter=turning; sprinter.p=flat.p; sprinter.distance=flat.distance;
    sprinter.lateral=flat.lateral; sprinter.heading=std::atan2(flat.forward.x,flat.forward.y); sprinter.rack=0; sprinter.speed=12;
    Nav::State open; Driver openDriver; Command open_cmd=Nav::Drive(track,open,openDriver,sprinter,nullptr,0,.02f,lockedAccess);
    printf("straight: target %.1f pace %.1f throttle %.2f boost %u\n",open.target,open.pace,open_cmd.throttle,open_cmd.boost);
    assert(open_cmd.boost && open_cmd.throttle>.95f);
    Sample near=RacingAt(track,1500); Car held=sprinter; held.p=near.p; held.distance=near.distance;
    held.lateral=near.lateral; held.heading=std::atan2(near.forward.x,near.forward.y);
    Nav::State blocked; Driver blockedDriver; Command held_cmd=Nav::Drive(track,blocked,blockedDriver,held,nullptr,0,.02f,lockedAccess);
    printf("behind the hull: room %.0f blocker %u throttle %.2f boost %u\n",blocked.room,(unsigned)blocked.hit.stop,held_cmd.throttle,held_cmd.boost);
    assert(!held_cmd.boost);
    puts("PASS the arc under the car never caps the pace, the boost fires flat out and not behind a hull");
    return 0;
}
