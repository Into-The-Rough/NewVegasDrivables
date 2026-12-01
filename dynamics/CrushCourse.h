#pragma once

#include <cmath>
#include <cstdio>
#include <cstring>

#include "PluginWord.h"

//car crush pieces a world publishes: a line of cars to drive along, a pit of cars to flatten against the clock,
//and a stepped tower of cars to climb. the cars are spawned by the plugin, the judge counts what the crush
//field says is flattened
namespace CrushCourse
{
	constexpr unsigned kMaxPieces = 8;
	constexpr unsigned kMaxCars = 64;
	constexpr unsigned kMaxPieceCars = 16;
	constexpr unsigned kMaxClears = 160;
	constexpr unsigned kMaxPieceClears = 64;
	constexpr unsigned kNameSize = 40;
	//a car counts once a track pressed this share into its height runs this share of its length, or this share
	//of its width across its middle half: driven over, however shallow. a wheel clipping a corner or an end does neither
	constexpr float kPressPast = 0.03f, kTrackSpan = 0.7f;
	//a jump between frames longer than this is a teleport
	constexpr float kMaxStep = 2500;
	//a longer gap between frames counts as this long toward a hold, a stall or time in the air
	constexpr float kMaxFrame = 0.25f;
	//a line run gives up when the ride sits this slow, metres per second, for this long off the cars. the ride is
	//on a car while its centre is within this much of the car's footprint, climbing on or rolling off included
	constexpr float kStallSpeed = 0.5f, kStallSeconds = 4, kOnCarMargin = 250;
	constexpr float kLineTimeout = 90, kTowerTimeout = 150;
	//a landing counts as a jump onto a car after this long in the air
	constexpr float kJumpOnAir = 0.4f;
	//the tower is topped once the ride sits on the top layer this long
	constexpr float kTopHold = 0.75f;
	//a pit run ends when the ride leaves the pit by this much, a tower run when it strays this far from the top
	constexpr float kPitExit = 700, kTowerLeave = 4200;

	struct Vec { float x = 0, y = 0, z = 0; };
	inline Vec Sub(Vec a, Vec b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
	inline float Flat(Vec a) { return std::sqrt(a.x * a.x + a.y * a.y); }

	enum class Kind : unsigned char { Line, Pit, Tower, Count };

	inline const char* KindName(Kind kind)
	{
		static const char* const names[] = { "line", "pit", "tower" };
		return (unsigned)kind < (unsigned)Kind::Count ? names[(unsigned)kind] : "";
	}

	struct Car
	{
		char plugin[64] = {};
		unsigned base = 0;
		Vec at;
		//the game's z angle, a car's local +x runs along (cos rz, -sin rz)
		float rz = 0;
		float halfLength = 0, halfWidth = 0;
	};

	//a spot where a copy of a base the plugin once spawned is a leftover from an earlier game, swept with the piece
	struct Clear
	{
		char plugin[64] = {};
		unsigned base = 0;
		Vec at;
		float rz = 0;
	};

	struct Piece
	{
		Kind kind = Kind::Line;
		char name[kNameSize] = {};
		//the start line through start, runs cross it along dir, a unit vector on the ground
		Vec start;
		float dirX = 0, dirY = 1, halfWidth = 0;
		Vec finish;
		Vec centre;
		float radius = 0, seconds = 0;
		//the tower's top layer: centre on the ground plan, z the height the ride's body has to reach on it, half extents along and across rz
		Vec top;
		float topHalfLength = 0, topHalfWidth = 0, topRz = 0;
		unsigned char firstCar = 0, carCount = 0, firstClear = 0, clearCount = 0;
		bool hasStart = false, hasFinish = false, hasArena = false, hasTop = false;
	};

	struct Course
	{
		char plugin[64] = {};
		unsigned world = 0;
		Piece pieces[kMaxPieces];
		Car cars[kMaxCars];
		Clear clears[kMaxClears];
		unsigned pieceCount = 0, carCount = 0, clearCount = 0;
	};

	//"DRV_CRUSH 1", "world <plugin> <hex low id>", then pieces each followed by their lines:
	//"piece <line|pit|tower> <name>", "start x y z dx dy halfWidth", "finish x y z" for a line,
	//"arena x y radius seconds" for a pit, "top x y z halfLength halfWidth rz" for a tower, and
	//"car <plugin> <hex low id> x y z rz halfLength halfWidth" and "clear <plugin> <hex low id> x y z rz". errors name the line
	inline bool Parse(const char* text, Course& course, char* error, size_t errorSize)
	{
		course = Course();
		auto fail = [&](unsigned line, const char* what) {
			if (error && errorSize) snprintf(error, errorSize, "line %u: %s", line, what);
			return false;
		};
		unsigned line = 0;
		bool header = false;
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
			char key[16] = {};
			int used = 0;
			if (sscanf(buffer, "%15s%n", key, &used) != 1 || key[0] == '#') continue;
			const char* rest = buffer + used;
			Piece* piece = course.pieceCount ? &course.pieces[course.pieceCount - 1] : nullptr;
			if (!header) {
				int version = 0;
				if (std::strcmp(key, "DRV_CRUSH") || sscanf(rest, "%d", &version) != 1 || version != 1)
					return fail(line, "expected DRV_CRUSH 1");
				header = true;
			}
			else if (!std::strcmp(key, "world")) {
				unsigned low = 0;
				const char* after = Drivables::PluginWord::Read(rest, course.plugin, sizeof(course.plugin));
				if (!after || sscanf(after, "%x", &low) != 1 || !low || low > 0xFFFFFF) return fail(line, "bad world");
				course.world = low;
			}
			else if (!std::strcmp(key, "piece")) {
				char kind[16] = {};
				int at = 0;
				if (sscanf(rest, "%15s %n", kind, &at) != 1) return fail(line, "bad piece");
				if (course.pieceCount >= kMaxPieces) return fail(line, "too many pieces");
				Piece& next = course.pieces[course.pieceCount];
				unsigned k = 0;
				while (k < (unsigned)Kind::Count && std::strcmp(kind, KindName((Kind)k))) k++;
				if (k == (unsigned)Kind::Count) return fail(line, "unknown piece kind");
				next.kind = (Kind)k;
				const char* name = rest + at;
				if (!*name) return fail(line, "piece without a name");
				snprintf(next.name, sizeof(next.name), "%s", name);
				next.firstCar = (unsigned char)course.carCount;
				next.firstClear = (unsigned char)course.clearCount;
				course.pieceCount++;
			}
			else if (!piece) return fail(line, "line before any piece");
			else if (!std::strcmp(key, "start")) {
				float dx = 0, dy = 0;
				if (sscanf(rest, "%f %f %f %f %f %f", &piece->start.x, &piece->start.y, &piece->start.z, &dx, &dy,
					&piece->halfWidth) != 6) return fail(line, "bad start");
				float length = std::sqrt(dx * dx + dy * dy);
				if (!std::isfinite(length) || length < 1e-4f || !(piece->halfWidth > 0)) return fail(line, "start needs a direction and a width");
				piece->dirX = dx / length;
				piece->dirY = dy / length;
				piece->hasStart = true;
			}
			else if (!std::strcmp(key, "finish")) {
				if (piece->kind != Kind::Line) return fail(line, "only a line has a finish");
				if (sscanf(rest, "%f %f %f", &piece->finish.x, &piece->finish.y, &piece->finish.z) != 3) return fail(line, "bad finish");
				piece->hasFinish = true;
			}
			else if (!std::strcmp(key, "arena")) {
				if (piece->kind != Kind::Pit) return fail(line, "only a pit has an arena");
				if (sscanf(rest, "%f %f %f %f", &piece->centre.x, &piece->centre.y, &piece->radius, &piece->seconds) != 4
					|| !(piece->radius > 0) || !(piece->seconds > 0)) return fail(line, "bad arena");
				piece->hasArena = true;
			}
			else if (!std::strcmp(key, "top")) {
				if (piece->kind != Kind::Tower) return fail(line, "only a tower has a top");
				if (sscanf(rest, "%f %f %f %f %f %f", &piece->top.x, &piece->top.y, &piece->top.z, &piece->topHalfLength,
					&piece->topHalfWidth, &piece->topRz) != 6 || !(piece->topHalfLength > 0) || !(piece->topHalfWidth > 0))
					return fail(line, "bad top");
				piece->hasTop = true;
			}
			else if (!std::strcmp(key, "car")) {
				if (course.carCount >= kMaxCars) return fail(line, "too many cars");
				if (piece->carCount >= kMaxPieceCars) return fail(line, "too many cars in one piece");
				Car& car = course.cars[course.carCount];
				const char* after = Drivables::PluginWord::Read(rest, car.plugin, sizeof(car.plugin));
				if (!after || sscanf(after, "%x %f %f %f %f %f %f", &car.base, &car.at.x, &car.at.y, &car.at.z, &car.rz, &car.halfLength, &car.halfWidth) != 7 || !car.base || car.base > 0xFFFFFF
					|| !(car.halfLength > 0) || !(car.halfWidth > 0)) return fail(line, "bad car");
				course.carCount++;
				piece->carCount++;
			}
			else if (!std::strcmp(key, "clear")) {
				if (course.clearCount >= kMaxClears) return fail(line, "too many clears");
				if (piece->clearCount >= kMaxPieceClears) return fail(line, "too many clears in one piece");
				Clear& clear = course.clears[course.clearCount];
				const char* after = Drivables::PluginWord::Read(rest, clear.plugin, sizeof(clear.plugin));
				if (!after || sscanf(after, "%x %f %f %f %f", &clear.base, &clear.at.x, &clear.at.y, &clear.at.z, &clear.rz) != 5
					|| !clear.base || clear.base > 0xFFFFFF) return fail(line, "bad clear");
				course.clearCount++;
				piece->clearCount++;
			}
			else return fail(line, "unknown key");
		}
		if (!header) return fail(line, "empty");
		if (!course.world) return fail(line, "no world");
		for (unsigned p = 0; p < course.pieceCount; p++) {
			const Piece& piece = course.pieces[p];
			if (!piece.hasStart || !piece.carCount) return fail(line, "a piece needs a start and cars");
			if (piece.kind == Kind::Line && !piece.hasFinish) return fail(line, "a line needs a finish");
			if (piece.kind == Kind::Pit && !piece.hasArena) return fail(line, "a pit needs an arena");
			if (piece.kind == Kind::Tower && !piece.hasTop) return fail(line, "a tower needs a top");
		}
		return true;
	}

	//how far a track pressed past the given share of the car's height runs: along the car as a share of its length,
	//or across its middle half as a share of its width, whichever is more. the field is a grid of columns on the
	//ground plan, axis is the car's length on the ground
	template <class Grid>
	inline float TrackSpan(const Grid& grid, unsigned columns, float axisX, float axisY, float past = kPressPast)
	{
		const unsigned cells = sizeof(grid.amount) / sizeof(grid.amount[0]);
		float axis = std::sqrt(axisX * axisX + axisY * axisY);
		if (columns < 2 || cells % columns || cells / columns < 2 || !std::isfinite(axis) || axis < 1e-3f) return 0;
		axisX /= axis;
		axisY /= axis;
		unsigned rows = cells / columns;
		const float big = 3.0e38f;
		float u0 = big, u1 = -big, v0 = big, v1 = -big, fu0 = big, fu1 = -big, fv0 = big, fv1 = -big;
		bool any = false;
		for (unsigned i = 0; i < cells; i++) {
			if (!grid.covered[i]) continue;
			float x = grid.minimum.x + (grid.maximum.x - grid.minimum.x) * (i % columns) / (columns - 1);
			float y = grid.minimum.y + (grid.maximum.y - grid.minimum.y) * (i / columns) / (rows - 1);
			float u = x * axisX + y * axisY, v = -x * axisY + y * axisX;
			u0 = (std::fmin)(u0, u); u1 = (std::fmax)(u1, u); v0 = (std::fmin)(v0, v); v1 = (std::fmax)(v1, v);
			if (!(grid.amount[i] >= past)) continue;
			any = true;
			fu0 = (std::fmin)(fu0, u); fu1 = (std::fmax)(fu1, u); fv0 = (std::fmin)(fv0, v); fv1 = (std::fmax)(fv1, v);
		}
		if (!any || !(u1 > u0) || !(v1 > v0)) return 0;
		float along = (fu1 - fu0) / (u1 - u0);
		bool middle = std::fabs((fu0 + fu1) - (u0 + u1)) * 0.5f <= 0.25f * (u1 - u0);
		float across = middle ? (fv1 - fv0) / (v1 - v0) : 0;
		return along > across ? along : across;
	}

	//signed distance along the start direction, and across it
	inline float Along(const Piece& piece, Vec at, Vec from) { return (at.x - from.x) * piece.dirX + (at.y - from.y) * piece.dirY; }
	inline float Across(const Piece& piece, Vec at, Vec from) { return (at.x - from.x) * -piece.dirY + (at.y - from.y) * piece.dirX; }

	//the step from a to b crosses the line through from, across the start direction within its half width, going forward
	inline bool CrossesForward(const Piece& piece, Vec from, Vec a, Vec b)
	{
		float da = Along(piece, a, from), db = Along(piece, b, from);
		if (!std::isfinite(da) || !std::isfinite(db) || !(da < 0 && db >= 0)) return false;
		float t = da / (da - db);
		Vec hit = { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, 0 };
		return std::fabs(Across(piece, hit, from)) <= piece.halfWidth;
	}

	//inside a box on the ground plan turned by the game's z angle
	inline bool InBox(Vec at, Vec centre, float rz, float halfLength, float halfWidth, float margin = 0)
	{
		float c = std::cos(rz), s = -std::sin(rz);
		float dx = at.x - centre.x, dy = at.y - centre.y;
		float along = dx * c + dy * s, across = -dx * s + dy * c;
		return std::fabs(along) <= halfLength + margin && std::fabs(across) <= halfWidth + margin;
	}

	struct Frame
	{
		Vec position;
		bool riding = false;
		//a ride that can press cars flat
		bool crusher = false;
		bool airborne = false;
		float time = 0, speed = 0;
		//how far a pressed track runs across each of the piece's cars, in course order
		const float* flat = nullptr;
	};

	enum class Event : unsigned char { None, Start, Refused, Crushed, JumpOn, Finish, Void };
	enum class Why : unsigned char { None, Lane, Stall, Time, Left, Dismount };

	struct Result
	{
		Event event = Event::None;
		Why why = Why::None;
		float seconds = 0;
		unsigned crushed = 0, bonus = 0, cars = 0;
		//the car a crush or a jump landed on, within the piece
		unsigned car = 0;
	};

	struct Run
	{
		bool active = false, ended = false;
		float start = 0, clock = 0, slow = 0, air = 0, onTop = 0;
		unsigned crushed = 0, bonus = 0;
		bool counted[kMaxPieceCars] = {};
		bool jumped[kMaxPieceCars] = {};
		Vec last;
		bool have = false, wasAirborne = false, wasInside = false, refused = false;
	};

	inline unsigned Score(const Run& run) { return run.crushed + run.bonus; }

	//every event this step produced for one piece, up to capacity
	inline unsigned Step(const Course& course, unsigned index, Run& run, const Frame& frame, Result* out, unsigned capacity)
	{
		unsigned count = 0;
		const Piece& piece = course.pieces[index];
		auto emit = [&](Event event, Why why = Why::None, unsigned car = 0) {
			if (count >= capacity) return;
			Result& r = out[count++];
			r.event = event;
			r.why = why;
			r.seconds = frame.time - run.start;
			r.crushed = run.crushed;
			r.bonus = run.bonus;
			r.cars = piece.carCount;
			r.car = car;
		};
		auto end = [&](Event event, Why why) {
			run.active = false;
			run.ended = true;
			emit(event, why);
		};
		bool had = run.have;
		float dt = had ? frame.time - run.clock : 0;
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		if (dt > kMaxFrame) dt = kMaxFrame;
		run.clock = frame.time;
		Vec from = run.last;
		bool moved = had && Flat(Sub(frame.position, from)) <= kMaxStep;
		run.last = frame.position;
		run.have = true;
		bool landed = run.wasAirborne && !frame.airborne;
		float air = run.air;
		run.air = frame.airborne ? run.air + dt : 0;
		run.wasAirborne = frame.airborne;
		if (!frame.riding) {
			run.have = false;
			if (run.active) end(Event::Void, Why::Dismount);
			return count;
		}
		bool inside = piece.kind == Kind::Pit
			&& Flat(Sub(frame.position, piece.centre)) <= piece.radius;
		bool entered = piece.kind == Kind::Pit ? inside && !run.wasInside && moved
			: moved && CrossesForward(piece, piece.start, from, frame.position);
		run.wasInside = inside;
		if (!run.active && entered && !run.ended) {
			if (!frame.crusher) {
				if (!run.refused) emit(Event::Refused);
				run.refused = true;
			}
			else {
				run.active = true;
				run.start = frame.time;
				run.slow = run.onTop = 0;
				emit(Event::Start);
			}
		}
		if (!run.active) return count;
		for (unsigned c = 0; c < piece.carCount && frame.flat; c++) {
			if (run.counted[c] || !(frame.flat[c] >= kTrackSpan)) continue;
			run.counted[c] = true;
			run.crushed++;
			emit(Event::Crushed, Why::None, c);
		}
		float elapsed = frame.time - run.start;
		switch (piece.kind) {
		case Kind::Line: {
			if (std::fabs(Across(piece, frame.position, piece.start)) > piece.halfWidth) { end(Event::Void, Why::Lane); break; }
			bool onCar = false;
			for (unsigned c = 0; c < piece.carCount && !onCar; c++) {
				const Car& car = course.cars[piece.firstCar + c];
				onCar = InBox(frame.position, car.at, car.rz, car.halfLength, car.halfWidth, kOnCarMargin);
			}
			run.slow = frame.speed < kStallSpeed && !onCar ? run.slow + dt : 0;
			if (run.slow > kStallSeconds) { end(Event::Void, Why::Stall); break; }
			if (elapsed > kLineTimeout) { end(Event::Void, Why::Time); break; }
			if (moved && CrossesForward(piece, piece.finish, from, frame.position)) end(Event::Finish, Why::None);
			break;
		}
		case Kind::Pit:
			if (landed && air >= kJumpOnAir)
				for (unsigned c = 0; c < piece.carCount; c++) {
					const Car& car = course.cars[piece.firstCar + c];
					if (run.jumped[c] || !InBox(frame.position, car.at, car.rz, car.halfLength, car.halfWidth)) continue;
					run.jumped[c] = true;
					run.bonus++;
					emit(Event::JumpOn, Why::None, c);
					break;
				}
			if (elapsed >= piece.seconds) end(Event::Finish, Why::Time);
			else if (Flat(Sub(frame.position, piece.centre)) > piece.radius + kPitExit) end(Event::Finish, Why::Left);
			break;
		case Kind::Tower:
			if (elapsed > kTowerTimeout) { end(Event::Void, Why::Time); break; }
			if (Flat(Sub(frame.position, piece.top)) > kTowerLeave) { end(Event::Void, Why::Left); break; }
			run.onTop = !frame.airborne && frame.position.z >= piece.top.z
				&& InBox(frame.position, piece.top, piece.topRz, piece.topHalfLength, piece.topHalfWidth) ? run.onTop + dt : 0;
			if (run.onTop >= kTopHold) end(Event::Finish, Why::None);
			break;
		default: break;
		}
		return count;
	}
}
