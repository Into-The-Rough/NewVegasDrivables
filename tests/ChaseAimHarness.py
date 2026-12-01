"""A weapon drawn on a ride turns the view off the mouse's line by a lead taken from the orbit's shape, the same from any camera place."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
fixture = r"""
#include <cassert>
#include <cmath>
#include <cstdio>
#include "camera/ChaseAim.h"

using namespace ChaseAim;
static const float kBlend = 0.15f;

static Vec3 Along(const Vec3& camera, float pitch, float yaw, float reach)
{
	float p = pitch * kDegrees, w = yaw * kDegrees;
	return { camera.x + reach * std::sin(w) * std::cos(p), camera.y + reach * std::cos(w) * std::cos(p), camera.z + reach * std::sin(p) };
}

static float Apart(const Vec3& camera, const Vec3& a, const Vec3& b)
{
	float ap, ay, bp, by;
	Angles(camera, a, ap, ay);
	Angles(camera, b, bp, by);
	return std::fmax(std::fabs(ap - bp), std::fabs(std::remainder(ay - by, 360.0f)));
}

static float Smooth(float t)
{
	t = std::fmax(0.0f, std::fmin(1.0f, t));
	return t * t * (3 - 2 * t);
}

//the horse's orbit from the logged rides: the low shape done 35 degrees under the pivot at 0.65 of the boom and 35 units down,
//the high shape 1.1 of the boom at 65 over it
struct Orbit {
	float boom, clearOver;
	void operator()(float elevation, float& over, float& across) const
	{
		float share = 1, drop = 0;
		if (elevation < 0) {
			float t = Smooth(-elevation / 35.0f);
			share = 1 - 0.35f * t;
			drop = 35.0f * t;
		} else share = 1 + 0.1f * Smooth(elevation / 65.0f);
		over = boom * std::sin(elevation * kDegrees) * share - drop - clearOver;
		across = boom * std::cos(elevation * kDegrees) * share;
	}
};

int main()
{
	//the pivot 205 over the player, the clear point 75 under it as the ride logged it
	const float kPivot = 205, kClear = kPivot - 75;
	const Orbit drawn{ 200, kClear - kPivot }, shortening{ 301, kClear - kPivot };
	float lead = Lead(-35.0f, 85.0f, drawn);
	//the drawn boom's traces kept 18.5 to 19.8 degrees
	assert(lead < -18.0f && lead > -21.0f);
	//the boom still shortening as the weapon came out, the ride's own log line: 13.8 degrees at 301
	float longLead = Lead(-35.0f, 85.0f, shortening);
	assert(std::fabs(longLead + 13.8f) < 0.3f);

	//from any place on the orbit the view looks the same lead off the mouse's line
	const Vec3 ride{ 0, 0, 3 };
	const Vec3 clear{ 0, 0, kClear };
	float widest = 0;
	for (float elevation = -35.0f; elevation <= 30.0f; elevation += 5.0f) {
		float over, across, pitch, yaw;
		drawn(elevation, over, across);
		const Vec3 camera{ 0, -across, kClear + over };
		Vec3 mouse = Along(camera, -elevation, 0.0f, 1000);
		State state;
		Vec3 look = Step(state, camera, mouse, ride, lead, true, true, true, kBlend);
		Angles(camera, look, pitch, yaw);
		assert(std::fabs(pitch + elevation - lead) < 0.01f && std::fabs(yaw) < 0.01f && state.weight == 0);
		float passes = camera.z + across * std::tan(pitch * kDegrees) - kClear;
		//from 15 degrees up to 30 down the line stays within 7 units of the clear point, to 45 down it still clears the rider's eye
		if (pitch > -30.5f) {
			assert(std::fabs(passes) < 7.0f);
			widest = std::fmax(widest, std::fabs(passes));
		}
		if (pitch > -45.5f) assert(passes > -30.0f);
	}

	//a level view stands the camera level with the clear point, where the logged zero lead stood it over the pivot
	{
		float over, across;
		drawn(lead, over, across);
		assert(std::fabs(over) < 0.5f);
	}

	//the ride holds the view until a weapon comes out, the view then eases off the ride to the led line and back on release
	const Vec3 camera{ 0, -234, 80 };
	Vec3 mouse = Along(camera, 23.3f, 0.0f, 1000);
	float ridePitch, rideYaw, pitch, yaw;
	Angles(camera, ride, ridePitch, rideYaw);
	State state;
	Vec3 look;
	for (unsigned i = 0; i < 120; i++) look = Step(state, camera, mouse, ride, lead, true, false, true, kBlend);
	assert(Apart(camera, look, ride) < 0.01f);
	float last = ridePitch;
	for (unsigned i = 0; i < 120; i++) {
		look = Step(state, camera, mouse, ride, lead, true, true, true, kBlend);
		Angles(camera, look, pitch, yaw);
		assert(pitch >= last - 0.001f && pitch <= 23.3f + lead + 0.01f);
		last = pitch;
		//a second pass in the same frame agrees and moves nothing on
		Vec3 again = Step(state, camera, mouse, ride, lead, true, true, false, kBlend);
		assert(Apart(camera, look, again) < 0.001f);
	}
	assert(std::fabs(pitch - 23.3f - lead) < 0.05f && state.weight < 0.001f);

	//the mouse then turns the view by its own amount, up and across
	Vec3 moved = Along(camera, 23.3f + 6.0f, -9.0f, 1000);
	look = Step(state, camera, moved, ride, lead, true, true, true, kBlend);
	Angles(camera, look, pitch, yaw);
	assert(std::fabs(pitch - 23.3f - lead - 6.0f) < 0.05f && std::fabs(std::remainder(yaw + 9.0f, 360.0f)) < 0.05f);

	//the led view never looks past the limit
	Angles(camera, Step(state, camera, Along(camera, -80.0f, 0, 1000), ride, lead, true, true, true, kBlend), pitch, yaw);
	assert(std::fabs(pitch + kPitchLimit) < 0.01f);

	//release hands the view back to the ride without a jump
	Vec3 before = Step(state, camera, mouse, ride, lead, true, true, false, kBlend);
	Vec3 after = Step(state, camera, mouse, ride, lead, true, false, true, kBlend);
	assert(Apart(camera, before, after) < 3.5f);
	for (unsigned i = 0; i < 120; i++) look = Step(state, camera, mouse, ride, lead, true, false, true, kBlend);
	assert(Apart(camera, look, ride) < 0.01f);

	//a weapon already out when the ride's view begins, the return from first person, takes the same lead at once
	state = State();
	look = Step(state, camera, Along(camera, -12.8f, 0, 1000), ride, lead, true, true, true, kBlend);
	Angles(camera, look, pitch, yaw);
	assert(std::fabs(pitch + 12.8f - lead) < 0.05f);

	//a pivot on the clear point, a framed ride's, needs no lead
	assert(std::fabs(Lead(-35.0f, 85.0f, Orbit{ 200, 0 })) < 0.01f);

	//an orbit that never comes down to the clear point leads from its lowest place onto that point
	{
		const Orbit high{ 200, -150 };
		float over, across, far = Lead(-35.0f, 85.0f, high);
		high(-35.0f, over, across);
		assert(over > 0 && std::fabs(far + 35.0f + std::atan2(over, across) / kDegrees) < 0.01f && far < lead);
	}

	//a shape that cannot be read leads nowhere
	assert(Lead(-35.0f, 85.0f, [](float, float& over, float& across) { over = across = NAN; }) == 0);

	//without a ride to look at the mouse's line is untouched and nothing is carried
	state = State();
	for (unsigned i = 0; i < 30; i++) Step(state, camera, mouse, ride, lead, true, false, true, kBlend);
	look = Step(state, camera, mouse, ride, lead, false, true, true, kBlend);
	assert(look.x == mouse.x && look.y == mouse.y && look.z == mouse.z && state.weight == 0);

	std::printf("chase aim: the logged horse sights %.1f degrees off the mouse's line with a weapon out, %.1f on a boom of 301, "
				"to 30 degrees down the line passes within %.0f units of the point over the rider's head, the mouse turns it one for one\n",
		lead, longLead, widest);
}
"""

with TemporaryDirectory() as directory:
    source = Path(directory) / "chase_aim.cpp"
    exe = Path(directory) / "chase_aim"
    source.write_text(fixture)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined", "-I", str(root), str(source), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
