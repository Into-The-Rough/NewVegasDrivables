#pragma once

#include <cmath>
#include <cstdio>
#include <cstring>

#include "PluginWord.h"

//a balloon course a world publishes: lift off from the cross, take the prize off the key pole, come
//back down as near the cross as the wind allows. the grab is timed from lift-off, the landing scored
//by its distance from the cross. the statics it needs are placed by the plugin from the same file
namespace BalloonCourse {
	constexpr unsigned kMaxPlaces = 8;
	constexpr unsigned kNameSize = 40;
	//a run gives up this long after lift-off
	constexpr float kTimeout = 900;
	//a touchdown this soon after lift-off is a hop on the cross, the run waits for a real lift-off
	constexpr float kHop = 5;
	//the prize sits this high over the basket floor at most and least to be in reach of a hand
	constexpr float kGrabLow = 20, kGrabHigh = 150;

	struct Vec {
		float x = 0, y = 0, z = 0;
	};

	inline float Flat(const Vec& a, const Vec& b) { return std::hypot(a.x - b.x, a.y - b.y); }

	struct Place {
		char plugin[64] = {};
		unsigned base = 0;
		Vec at;
		float rz = 0;
	};

	struct Course {
		unsigned world = 0;
		char plugin[64] = {};
		char name[kNameSize] = {};
		Vec cross, key;
		float launch = 0, reach = 0;
		Place places[kMaxPlaces];
		unsigned placeCount = 0;
	};

	//"DRV_BALLOON 1", "world <plugin> <hex low id>", "name <text>", "cross x y z launchRadius",
	//"key x y z reach" and "place <plugin> <hex low id> x y z rz". errors name the line
	inline bool Parse(const char* text, Course& course, char* error, size_t errorSize)
	{
		course = Course();
		auto fail = [&](unsigned line, const char* what) {
			if (error && errorSize) snprintf(error, errorSize, "line %u: %s", line, what);
			return false;
		};
		unsigned line = 0;
		bool header = false, cross = false, key = false;
		const char* cursor = text;
		char buffer[256];
		while (cursor && *cursor) {
			const char* end = std::strchr(cursor, '\n');
			size_t length = end ? (size_t)(end - cursor) : std::strlen(cursor);
			line++;
			if (length >= sizeof(buffer)) return fail(line, "line too long");
			std::memcpy(buffer, cursor, length);
			buffer[length] = 0;
			cursor = end ? end + 1 : nullptr;
			if (length && buffer[length - 1] == '\r') buffer[--length] = 0;
			char word[16] = {};
			int used = 0;
			if (sscanf(buffer, "%15s%n", word, &used) != 1 || word[0] == '#') continue;
			const char* rest = buffer + used;
			if (!header) {
				int version = 0;
				if (std::strcmp(word, "DRV_BALLOON") || sscanf(rest, "%d", &version) != 1 || version != 1)
					return fail(line, "expected DRV_BALLOON 1");
				header = true;
			} else if (!std::strcmp(word, "world")) {
				unsigned low = 0;
				const char* after = Drivables::PluginWord::Read(rest, course.plugin, sizeof(course.plugin));
				if (!after || sscanf(after, "%x", &low) != 1 || !low || low > 0xFFFFFF) return fail(line, "bad world");
				course.world = low;
			} else if (!std::strcmp(word, "name")) {
				while (*rest == ' ' || *rest == '\t') rest++;
				if (!*rest) return fail(line, "bad name");
				snprintf(course.name, sizeof(course.name), "%s", rest);
			} else if (!std::strcmp(word, "cross")) {
				Vec& c = course.cross;
				if (sscanf(rest, "%f %f %f %f", &c.x, &c.y, &c.z, &course.launch) != 4 || !(course.launch > 0)) return fail(line, "bad cross");
				cross = true;
			} else if (!std::strcmp(word, "key")) {
				Vec& k = course.key;
				if (sscanf(rest, "%f %f %f %f", &k.x, &k.y, &k.z, &course.reach) != 4 || !(course.reach > 0)) return fail(line, "bad key");
				key = true;
			} else if (!std::strcmp(word, "place")) {
				if (course.placeCount >= kMaxPlaces) return fail(line, "too many places");
				Place& p = course.places[course.placeCount];
				const char* after = Drivables::PluginWord::Read(rest, p.plugin, sizeof(p.plugin));
				if (!after || sscanf(after, "%x %f %f %f %f", &p.base, &p.at.x, &p.at.y, &p.at.z, &p.rz) != 5 || !p.base || p.base > 0xFFFFFF)
					return fail(line, "bad place");
				course.placeCount++;
			} else return fail(line, "unknown line");
		}
		if (!header) return fail(line, "expected DRV_BALLOON 1");
		if (!course.world || !cross || !key || !course.name[0]) return fail(line, "needs a world, a name, a cross and a key");
		return true;
	}

	enum class Phase : unsigned char {
		Idle,
		Ready,
		Flying,
		Grabbed
	};
	enum class Event : unsigned char {
		Ready,
		Start,
		Grab,
		Untimed,
		Land,
		Void
	};
	enum class Why : unsigned char {
		None,
		Early,
		Left,
		Time
	};

	struct Run {
		Phase phase = Phase::Idle;
		float started = 0, grabbed = 0;
		bool told = false; //the untimed grab has been explained once this flight
	};

	struct Frame {
		bool balloon = false; //the player flies a balloon
		Vec at; //the basket floor
		bool grounded = true;
		float sink = 0; //m/s of the last touchdown
		float time = 0;
	};

	struct Result {
		Event event = Event::Ready;
		Why why = Why::None;
		float seconds = 0; //lift-off to grab
		float distance = 0; //metres from the cross at touchdown
		float sink = 0;
	};

	inline bool InReach(const Course& c, const Vec& at)
	{
		float over = c.key.z - at.z;
		return over >= kGrabLow && over <= kGrabHigh && Flat(c.key, at) <= c.reach;
	}

	inline unsigned Step(const Course& c, Run& run, const Frame& f, Result* out, unsigned capacity)
	{
		unsigned count = 0;
		auto emit = [&](Event event, Why why = Why::None) -> Result& {
			static Result spare;
			Result& r = count < capacity ? out[count++] : spare;
			r = Result();
			r.event = event;
			r.why = why;
			return r;
		};
		bool running = run.phase == Phase::Flying || run.phase == Phase::Grabbed;
		if (!f.balloon) {
			if (running) emit(Event::Void, Why::Left);
			run = Run();
			return count;
		}
		if (running && f.time - run.started > kTimeout) {
			emit(Event::Void, Why::Time);
			run = Run();
			return count;
		}
		bool onCross = Flat(f.at, c.cross) <= c.launch;
		switch (run.phase) {
			case Phase::Idle:
				if (f.grounded) {
					run.told = false;
					if (onCross) {
						run.phase = Phase::Ready;
						emit(Event::Ready);
					}
				} else if (!run.told && InReach(c, f.at)) {
					run.told = true;
					emit(Event::Untimed);
				}
				break;
			case Phase::Ready:
				if (f.grounded && !onCross) run.phase = Phase::Idle;
				else if (!f.grounded) {
					run.phase = Phase::Flying;
					run.started = f.time;
					emit(Event::Start);
				}
				break;
			case Phase::Flying:
				if (InReach(c, f.at)) {
					run.phase = Phase::Grabbed;
					run.grabbed = f.time;
					emit(Event::Grab).seconds = f.time - run.started;
				} else if (f.grounded) {
					if (f.time - run.started < kHop && onCross) run.phase = Phase::Ready;
					else {
						emit(Event::Void, Why::Early);
						run = Run();
					}
				}
				break;
			case Phase::Grabbed:
				if (f.grounded) {
					Result& r = emit(Event::Land);
					r.seconds = run.grabbed - run.started;
					r.distance = Flat(f.at, c.cross) / 70.0f;
					r.sink = f.sink;
					run = Run();
				}
				break;
		}
		return count;
	}
}
