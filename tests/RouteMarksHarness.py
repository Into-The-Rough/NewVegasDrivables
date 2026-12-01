"""A ride route's marks: a mark is announced once as the ride passes it, a stop has the ride pull up and stand for its
wait or until it is sent on, a ride joining or resuming its route says nothing twice, and a route without marks drives
as it always did."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os
import re
import subprocess

root = Path(__file__).resolve().parents[1]


def flat(path):
    return re.sub(r'\s+', ' ', (root / path).read_text())


def body(source, marker):
    start = source.index(marker)
    brace = source.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


fixture = r'''
#include "dynamics/RouteMarks.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

struct Car { float x = 0, y = 0, heading = 0, speed = 0; };
struct Heard { std::string name; bool stands; float at; };

//a straight road north, a point every 250 units
static AiSteering::State Road(size_t points)
{
	AiSteering::State route;
	for (size_t i = 0; i < points; i++) route.route.push_back({0, 250.0f * i, 0});
	route.phase = AiSteering::kDriving;
	return route;
}

//the navigation's frame: the follower, then the marks
static void Frame(AiSteering::State& route, Car& car, std::vector<Heard>& heard, float dt)
{
	AiSteering::Command c = AiSteering::Step(route, car.x, car.y, car.heading, car.speed, 12.0f, dt);
	car.speed += (c.throttle * 6.0f - c.brake * 14.0f) * dt;
	if (car.speed < 0) car.speed = 0;
	car.heading += c.steer * 0.5f * dt;
	car.x += std::sin(car.heading) * car.speed * 70.0f * dt;
	car.y += std::cos(car.heading) * car.speed * 70.0f * dt;
	RouteMarks::Step(route, dt);
	while (const RouteMarks::Mark* mark = RouteMarks::Reached(route))
		heard.push_back({mark->name, route.marks.standing, car.y});
}

static float Drive(AiSteering::State& route, Car& car, std::vector<Heard>& heard, float seconds)
{
	float t = 0;
	for (; t < seconds && route.phase != AiSteering::kDone && route.phase != AiSteering::kAborted; t += 1 / 60.0f)
		Frame(route, car, heard, 1 / 60.0f);
	return t;
}

int main()
{
	assert(RouteMarks::NameValid("gate_2-b") && !RouteMarks::NameValid("") && !RouteMarks::NameValid("two words")
		&& !RouteMarks::NameValid("0123456789012345678901234567890123456789"));

	//no marks: the ride drives to the end of its route and is done
	{
		AiSteering::State route = Road(12);
		RouteMarks::Join(route);
		Car car;
		std::vector<Heard> heard;
		Drive(route, car, heard, 120);
		assert(route.phase == AiSteering::kDone && heard.empty() && !route.standing);
		assert(std::fabs(car.y - 2750.0f) < 200.0f);
	}

	//a mark is announced once as the ride passes it, the ride never slows for it
	{
		AiSteering::State route = Road(16);
		RouteMarks::Add(route, 4, "bridge", 0);
		RouteMarks::Add(route, 9, "ambush", 0);
		RouteMarks::Join(route);
		Car car;
		std::vector<Heard> heard;
		Drive(route, car, heard, 120);
		assert(route.phase == AiSteering::kDone && heard.size() == 2);
		assert(heard[0].name == "bridge" && !heard[0].stands && std::fabs(heard[0].at - 1000.0f) < 200.0f);
		assert(heard[1].name == "ambush" && !heard[1].stands && std::fabs(heard[1].at - 2250.0f) < 200.0f);
	}

	//a timed stop: the ride pulls up at the mark, stands its wait and drives on to the end
	{
		AiSteering::State route = Road(16);
		RouteMarks::Add(route, 6, "pause", 5.0f);
		RouteMarks::Join(route);
		assert(route.stop == 6);
		Car car;
		std::vector<Heard> heard;
		float t = 0;
		for (; t < 60 && !route.marks.standing; t += 1 / 60.0f) Frame(route, car, heard, 1 / 60.0f);
		assert(route.marks.standing && route.standing && heard.size() == 1 && heard[0].name == "pause" && heard[0].stands);
		assert(car.speed < 0.6f && std::fabs(car.y - 1500.0f) < 200.0f);
		float stoodAt = car.y, stood = 0;
		for (; stood < 30 && route.marks.standing; stood += 1 / 60.0f) Frame(route, car, heard, 1 / 60.0f);
		assert(std::fabs(stood - 5.0f) < 0.1f && std::fabs(car.y - stoodAt) < 20.0f);
		assert(route.stop == (size_t)-1 && !route.standing);
		Drive(route, car, heard, 120);
		assert(route.phase == AiSteering::kDone && heard.size() == 1 && route.strikes == 0);
	}

	//a stop without a time stands until the ride is sent on, a ride that stands at none cannot be sent on
	{
		AiSteering::State route = Road(16);
		RouteMarks::Add(route, 3, "early", 0);
		RouteMarks::Add(route, 6, "gate", -1.0f);
		RouteMarks::Add(route, 10, "second", -1.0f);
		RouteMarks::Join(route);
		Car car;
		std::vector<Heard> heard;
		assert(!RouteMarks::SendOn(route));
		Drive(route, car, heard, 60);
		assert(route.phase == AiSteering::kDriving && route.marks.standing && heard.size() == 2 && heard[1].name == "gate");
		assert(std::fabs(car.y - 1500.0f) < 200.0f && car.speed < 0.6f && route.strikes == 0);
		assert(RouteMarks::SendOn(route));
		Frame(route, car, heard, 1 / 60.0f);
		assert(!route.marks.standing && route.stop == 10);
		Drive(route, car, heard, 60);
		assert(route.marks.standing && heard.size() == 3 && heard[2].name == "second" && std::fabs(car.y - 2500.0f) < 200.0f);
		assert(RouteMarks::SendOn(route));
		Drive(route, car, heard, 60);
		assert(route.phase == AiSteering::kDone && heard.size() == 3);
	}

	//a ride joining its route part way has the marks behind it passed without a word
	{
		AiSteering::State route = Road(16);
		RouteMarks::Add(route, 2, "behind", -1.0f);
		RouteMarks::Add(route, 8, "ahead", 0);
		route.cursor = 5;
		RouteMarks::Join(route);
		assert(route.marks.next == 1 && route.stop == (size_t)-1);
		Car car;
		car.y = 1250.0f;
		std::vector<Heard> heard;
		Drive(route, car, heard, 120);
		assert(route.phase == AiSteering::kDone && heard.size() == 1 && heard[0].name == "ahead");
	}

	//a ride saved standing at a stop stands there again after the load and does not announce it twice
	{
		AiSteering::State route = Road(16);
		RouteMarks::Add(route, 3, "early", 0);
		RouteMarks::Add(route, 6, "gate", -1.0f);
		route.cursor = 6;
		RouteMarks::Join(route);
		RouteMarks::Resume(route, 1, true);
		Car car;
		car.y = 1400.0f;
		std::vector<Heard> heard;
		Drive(route, car, heard, 20);
		assert(route.marks.standing && route.standing && heard.empty() && car.speed < 0.6f);
		assert(RouteMarks::SendOn(route));
		Drive(route, car, heard, 120);
		assert(route.phase == AiSteering::kDone && heard.empty());
	}

	//a ride saved just after it was sent on does not stand at that stop again
	{
		AiSteering::State route = Road(16);
		RouteMarks::Add(route, 6, "gate", -1.0f);
		route.cursor = 6;
		RouteMarks::Join(route);
		RouteMarks::Resume(route, 1, false);
		Car car;
		car.y = 1400.0f;
		std::vector<Heard> heard;
		Drive(route, car, heard, 120);
		assert(route.phase == AiSteering::kDone && heard.empty());
	}

	//a saved count from a longer route is held to the marks there are
	{
		AiSteering::State route = Road(8);
		RouteMarks::Add(route, 3, "only", 0);
		RouteMarks::Join(route);
		RouteMarks::Resume(route, 40, true);
		assert(route.marks.next == 1 && !route.marks.standing);
	}

	//marks at the route's end are announced as the route ends, a stop there is the arrival itself
	{
		AiSteering::State route = Road(8);
		RouteMarks::Add(route, 7, "end", -1.0f);
		RouteMarks::Join(route);
		Car car;
		std::vector<Heard> heard;
		Drive(route, car, heard, 120);
		assert(route.phase == AiSteering::kDone && heard.size() == 1 && heard[0].name == "end" && !heard[0].stands);
	}

	//a later mark on the same point replaces the earlier one
	{
		AiSteering::State route = Road(8);
		RouteMarks::Add(route, 3, "first", 0);
		RouteMarks::Add(route, 3, "second", 2.0f);
		assert(route.marks.list.size() == 1 && std::string(route.marks.list[0].name) == "second");
	}

	//a new route clears the marks of the old
	{
		AiSteering::State route = Road(8);
		RouteMarks::Add(route, 3, "old", -1.0f);
		route = AiSteering::State();
		assert(route.marks.list.empty() && route.stop == (size_t)-1);
	}
	return 0;
}
'''

with TemporaryDirectory() as tmp:
    path = Path(tmp) / 'route_marks.cpp'
    binary = Path(tmp) / 'route_marks'
    path.write_text(fixture)
    subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-I', str(root), '-I', str(root / 'dynamics'),
                    str(path), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)

#the route file carries the marks, the navigation runs them after the follower and queues what the ride reached
navigation = flat('drivables/RideNavigation.cpp')
load = body(navigation, 'bool LoadRoute(State& state, const char* name, const char* defaultRoute)')
assert 'sscanf_s(line, "%f %f %f %63s %f", &p.x, &p.y, &p.z, name, (unsigned)sizeof name, &wait)' in load
assert load.index('RouteMarks::Add(state.route, state.route.route.size(), name') < load.index('state.route.route.push_back(p);')
assert navigation.index('cmd = AiSteering::Step(state.route,') < navigation.index('RouteMarks::Step(state.route, dt);') \
    < navigation.index('while (const RouteMarks::Mark* mark = RouteMarks::Reached(state.route))')
assert 'RideEvents::QueueWaypoint(veh->refID, RideDriverForVehicle(veh->refID), mark->name, stands);' in navigation

#every ride start joins the marks at its cursor, a resumed ride takes the marks it saved
core = flat('Drivables.cpp')
start = body(core, 'static bool StartRideOnBank(TESObjectREFR* veh, const char** outError)')
assert start.index('s_cur->navigation.route.cursor = nearest;') < start.index('RouteMarks::Join(s_cur->navigation.route);')
redirect = body(core, 'Redirect RedirectLive(const RideRequests::Request& req, const char** outError)')
assert redirect.index('s_cur->navigation.route.cursor = NearestRoutePoint(veh, best);') < redirect.index('RouteMarks::Join(s_cur->navigation.route);')
begin = body(core, 'bool Begin(TESObjectREFR* veh, const RideRequests::Request& req, const char** outError)')
assert begin.index('StartRideOnBank(veh, outError)') < begin.index('RouteMarks::Resume(s_cur->navigation.route, req.marksPassed, req.standing);')
assert 'if (req.marksPassed != RideRequests::Request::kMarksUnknown)' in begin
resumable = body(core, 'bool ReadResumableRide(unsigned index, RideRequests::SavedRide& out)')
assert 'out.standing = marks.standing;' in resumable and 'out.marksPassed =' in resumable
send = body(core, 'bool ContinueRide(UInt32 vehRefID)')
assert 'bank->navigation.mode != kNav_Route' in send and 'RouteMarks::SendOn(bank->navigation.route)' in send
requests = flat('drivables/RideRequests.cpp')
assert int(re.search(r'constexpr UInt32 kRideRecordVersion = (\d+);', requests).group(1)) >= 5
assert requests.index('ser->WriteRecord8(r.playerSeat);') < requests.index('ser->WriteRecord16(r.marksPassed);') \
    < requests.index('ser->WriteRecord8(r.standing ? 1 : 0);')
assert 'if (version >= 5) { r.marksPassed = ser->ReadRecord16(); r.standing = ser->ReadRecord8() != 0; }' in requests
assert 'req.marksPassed = r.marksPassed; req.standing = r.standing;' in requests

#the recorder writes a mark on its point's line, the script surface names and sends on
recorder = flat('drivables/RouteRecorder.cpp')
mark = body(recorder, 'bool Mark(const char* name, float wait, const char** error)')
assert 'RouteMarks::NameValid(name)' in mark and 'if (Flat(at, s_points.back().at) > kMarkSnap) s_points.push_back({at});' in mark
assert 'if (point.mark[0]) fprintf(file, " %s %.1f", point.mark, point.wait);' in recorder
commands = flat('commands/DrvCommands.cpp')
assert commands.count('"Drv:OnRideWaypoint"') == 2
assert 'waypointParams[] = {kEvParam_AnyForm, kEvParam_AnyForm, kEvParam_String, kEvParam_Int};' in commands.replace('{ ', '{').replace(' }', '}')
assert 'constexpr UInt8 kEvParam_String = 2;' in commands
seats = flat('commands/SeatCommands.cpp')
order = [seats.index('RegisterCommand(&kCommandInfo_' + name + ')') for name in ('DrvSeatPlayer', 'DrvRecordRoute', 'DrvMarkRoute', 'DrvContinueRide')]
assert order == sorted(order) and 'nvse->SetOpcodeBase(0x40EC);' in seats
events = flat('drivables/RideEvents.cpp')
assert 's_waypointEvents.clear();' in body(events, 'void RideEvents::ClearVehicles()')
print('PASS route marks are announced once, stops stand for their wait or until sent on, joins and resumes say nothing twice')
