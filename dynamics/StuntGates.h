#pragma once

#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>

#include "PluginWord.h"

//set pieces a world publishes as gates: a flat rectangle or disc the ride's path has to cross.
//a hoop course and a pylon race are ordered and timed, the rest are single passes. the world
//builder writes the gates from the same numbers it places the pieces with
namespace StuntGates
{
	constexpr unsigned kMaxPieces = 48;
	constexpr unsigned kMaxGates = 160;
	constexpr unsigned kNameSize = 40;
	//a jump between frames longer than this is a teleport, not a flight path
	constexpr float kMaxStep = 2500;
	//a timed course or lap gives up after this long without reaching its next gate
	constexpr float kCourseTimeout = 75;
	//a fly-through has to leave by the far end this soon after entering
	constexpr float kThroughSeconds = 4;
	//body up world z at or below which the wings stand on edge
	constexpr float kKnifeEdgeUp = 0.5f;

	struct Vec { float x = 0, y = 0, z = 0; };
	inline Vec Sub(Vec a, Vec b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
	inline Vec Add(Vec a, Vec b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
	inline Vec Scale(Vec a, float s) { return { a.x * s, a.y * s, a.z * s }; }
	inline float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	inline Vec Cross(Vec a, Vec b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
	inline float Length(Vec a) { return std::sqrt(Dot(a, a)); }

	enum class Kind : unsigned char { Hoops, Pylons, Under, KnifeEdge, Through, Ring, Trucks, Count };
	//who a piece is for: aircraft, ground rides, or both
	enum class Mode : unsigned char { Any, Air, Ground };
	enum class Shape : unsigned char { Rect, Disc };

	struct Gate
	{
		Vec centre, normal, up;
		float halfWidth = 0, halfHeight = 0;
		Shape shape = Shape::Rect;
		unsigned char piece = 0, order = 0;
		//a pylon race gate between a pylon and the middle, crossing it voids the lap
		bool cut = false;
	};

	struct Piece
	{
		Kind kind = Kind::Under;
		Mode mode = Mode::Any;
		char name[kNameSize] = {};
		unsigned char first = 0, count = 0, steps = 0;
	};

	struct Course
	{
		unsigned world = 0;
		char plugin[64] = {};
		Piece pieces[kMaxPieces];
		Gate gates[kMaxGates];
		unsigned pieceCount = 0, gateCount = 0;
	};

	inline const char* KindName(Kind kind)
	{
		static const char* const names[] = { "hoops", "pylons", "under", "knife_edge", "through", "ring", "trucks" };
		return (unsigned)kind < (unsigned)Kind::Count ? names[(unsigned)kind] : "";
	}

	inline bool Normalise(Vec& v)
	{
		float length = Length(v);
		if (!std::isfinite(length) || length < 1e-4f) return false;
		v = Scale(v, 1 / length);
		return true;
	}

	//one course per text, "DRV_STUNTS 1", "world <plugin> <hex low id>", then pieces each followed
	//by their gates: "piece <kind> <any|air|ground> <name>" and
	//"gate|cut <rect|disc> cx cy cz nx ny nz ux uy uz halfWidth halfHeight". errors name the line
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
			if (!header) {
				int version = 0;
				if (std::strcmp(key, "DRV_STUNTS") || sscanf(rest, "%d", &version) != 1 || version != 1)
					return fail(line, "expected DRV_STUNTS 1");
				header = true;
			}
			else if (!std::strcmp(key, "world")) {
				char plugin[64] = {};
				unsigned low = 0;
				const char* after = Drivables::PluginWord::Read(rest, plugin, sizeof(plugin));
				if (!after || sscanf(after, "%x", &low) != 1 || !low || low > 0xFFFFFF) return fail(line, "bad world");
				std::memcpy(course.plugin, plugin, sizeof(plugin));
				course.world = low;
			}
			else if (!std::strcmp(key, "piece")) {
				char kind[16] = {}, mode[16] = {};
				int at = 0;
				if (sscanf(rest, "%15s %15s %n", kind, mode, &at) != 2) return fail(line, "bad piece");
				if (course.pieceCount >= kMaxPieces) return fail(line, "too many pieces");
				Piece& piece = course.pieces[course.pieceCount];
				unsigned k = 0;
				while (k < (unsigned)Kind::Count && std::strcmp(kind, KindName((Kind)k))) k++;
				if (k == (unsigned)Kind::Count) return fail(line, "unknown piece kind");
				piece.kind = (Kind)k;
				if (!std::strcmp(mode, "any")) piece.mode = Mode::Any;
				else if (!std::strcmp(mode, "air")) piece.mode = Mode::Air;
				else if (!std::strcmp(mode, "ground")) piece.mode = Mode::Ground;
				else return fail(line, "unknown piece mode");
				const char* name = rest + at;
				if (!*name) return fail(line, "piece without a name");
				snprintf(piece.name, sizeof(piece.name), "%s", name);
				piece.first = (unsigned char)course.gateCount;
				course.pieceCount++;
			}
			else if (!std::strcmp(key, "gate") || !std::strcmp(key, "cut")) {
				if (!course.pieceCount) return fail(line, "gate before any piece");
				if (course.gateCount >= kMaxGates) return fail(line, "too many gates");
				char shape[8] = {};
				Gate gate;
				if (sscanf(rest, "%7s %f %f %f %f %f %f %f %f %f %f %f", shape,
					&gate.centre.x, &gate.centre.y, &gate.centre.z, &gate.normal.x, &gate.normal.y, &gate.normal.z,
					&gate.up.x, &gate.up.y, &gate.up.z, &gate.halfWidth, &gate.halfHeight) != 12)
					return fail(line, "bad gate");
				if (!std::strcmp(shape, "rect")) gate.shape = Shape::Rect;
				else if (!std::strcmp(shape, "disc")) gate.shape = Shape::Disc;
				else return fail(line, "unknown gate shape");
				if (!Normalise(gate.normal) || !Normalise(gate.up) || std::fabs(Dot(gate.normal, gate.up)) > 0.01f)
					return fail(line, "gate axes must be unit and square");
				if (!(gate.halfWidth > 0) || !(gate.halfHeight > 0)) return fail(line, "gate needs a size");
				Piece& piece = course.pieces[course.pieceCount - 1];
				gate.piece = (unsigned char)(course.pieceCount - 1);
				gate.cut = key[0] == 'c';
				if (gate.cut && piece.kind != Kind::Pylons) return fail(line, "only a pylon race has cut gates");
				gate.order = gate.cut ? 0 : piece.steps++;
				course.gates[course.gateCount++] = gate;
				piece.count++;
			}
			else return fail(line, "unknown key");
		}
		if (!header) return fail(line, "empty");
		if (!course.world) return fail(line, "no world");
		for (unsigned p = 0; p < course.pieceCount; p++) {
			const Piece& piece = course.pieces[p];
			if (!piece.steps) return fail(line, "a piece has no gates");
			if (piece.kind == Kind::Through && piece.steps != 2) return fail(line, "a fly-through needs two gates");
			if ((piece.kind == Kind::Hoops || piece.kind == Kind::Pylons) && piece.steps < 2) return fail(line, "a course needs two gates");
		}
		return true;
	}

	//where the step from a to b crosses the gate, +1 along its normal, -1 against, 0 not through it
	inline int Crossing(const Gate& gate, Vec a, Vec b)
	{
		float da = Dot(Sub(a, gate.centre), gate.normal), db = Dot(Sub(b, gate.centre), gate.normal);
		if (!std::isfinite(da) || !std::isfinite(db) || (da < 0) == (db < 0) || da == db) return 0;
		Vec hit = Add(a, Scale(Sub(b, a), da / (da - db)));
		Vec offset = Sub(hit, gate.centre);
		float up = Dot(offset, gate.up), across = Dot(offset, Cross(gate.up, gate.normal));
		bool inside = gate.shape == Shape::Disc
			? up * up + across * across <= gate.halfWidth * gate.halfWidth
			: std::fabs(up) <= gate.halfHeight && std::fabs(across) <= gate.halfWidth;
		return inside ? (db > da ? 1 : -1) : 0;
	}

	struct Frame
	{
		Vec position;
		//the ride's body up in world space
		Vec up = { 0, 0, 1 };
		bool aircraft = false;
		bool airborne = false;
		float time = 0;
	};

	enum class Event : unsigned char { None, CourseStart, CourseStep, CourseFinish, CourseVoid, Pass, Trucks };

	struct Result
	{
		Event event = Event::None;
		unsigned char piece = 0;
		//a course step reached, of total, a truck count
		unsigned step = 0, total = 0;
		float seconds = 0;
		//the lap was void because of this pylon
		unsigned cutPylon = 0;
	};

	struct PieceState
	{
		bool running = false;
		unsigned next = 0;
		float start = 0, last = 0;
		//a fly-through's first gate and when it was crossed, a truck line's count this flight
		int entered = -1;
		float enteredAt = 0;
		unsigned trucks = 0;
	};

	struct State
	{
		PieceState pieces[kMaxPieces];
		Vec last;
		bool have = false, wasAirborne = false;
	};

	inline void Reset(State& s) { s = State(); }

	inline bool Eligible(const Piece& piece, const Frame& frame)
	{
		if (piece.mode == Mode::Air && !frame.aircraft) return false;
		if (piece.mode == Mode::Ground && frame.aircraft) return false;
		return true;
	}

	//the gate a running course or lap wants next, the course reached last when two run. the aim is on
	//the gate's centre line, level with the ride along a gate taller or wider than it is round
	inline bool NextAim(const Course& course, const State& s, Vec at, unsigned& piece, unsigned& step, Vec& aim)
	{
		auto clamp = [](float v, float reach) { return v < -reach ? -reach : v > reach ? reach : v; };
		bool found = false;
		float latest = 0;
		for (unsigned p = 0; p < course.pieceCount; p++) {
			const PieceState& ps = s.pieces[p];
			const Piece& candidate = course.pieces[p];
			if (!ps.running || !candidate.steps || (candidate.kind != Kind::Hoops && candidate.kind != Kind::Pylons)) continue;
			if (found && ps.last < latest) continue;
			unsigned order = ps.next % candidate.steps;
			for (unsigned g = candidate.first; g < candidate.first + candidate.count && g < course.gateCount; g++) {
				const Gate& gate = course.gates[g];
				if (gate.cut || gate.order != order) continue;
				Vec across = Cross(gate.up, gate.normal), offset = Sub(at, gate.centre);
				float round = gate.halfWidth < gate.halfHeight ? gate.halfWidth : gate.halfHeight;
				float up = clamp(Dot(offset, gate.up), gate.halfHeight - round);
				float side = clamp(Dot(offset, across), gate.halfWidth - round);
				aim = Add(gate.centre, Add(Scale(gate.up, up), Scale(across, side)));
				piece = p;
				step = order + 1;
				latest = ps.last;
				found = true;
				break;
			}
		}
		return found;
	}

	//every event this step produced, in gate order, up to capacity
	inline unsigned Advance(const Course& course, State& s, const Frame& frame, Result* out, unsigned capacity)
	{
		unsigned count = 0;
		auto emit = [&](const Result& r) { if (count < capacity) out[count++] = r; };
		bool landed = s.wasAirborne && !frame.airborne;
		s.wasAirborne = frame.airborne;
		//a truck line counts while the ride is in the air and totals up when it comes down
		if (landed)
			for (unsigned p = 0; p < course.pieceCount; p++) {
				PieceState& ps = s.pieces[p];
				if (course.pieces[p].kind != Kind::Trucks || !ps.trucks) continue;
				Result r; r.event = Event::Trucks; r.piece = (unsigned char)p; r.step = ps.trucks;
				emit(r);
				ps.trucks = 0;
			}
		for (unsigned p = 0; p < course.pieceCount; p++) {
			PieceState& ps = s.pieces[p];
			const Piece& piece = course.pieces[p];
			if (ps.running && frame.time - ps.last > kCourseTimeout) {
				ps.running = false;
				Result r; r.event = Event::CourseVoid; r.piece = (unsigned char)p;
				emit(r);
			}
			if (ps.entered >= 0 && frame.time - ps.enteredAt > kThroughSeconds) ps.entered = -1;
			if (piece.kind == Kind::Trucks && !frame.airborne) ps.trucks = 0;
		}
		Vec from = s.last;
		bool have = s.have;
		s.last = frame.position;
		s.have = true;
		if (!have || Length(Sub(frame.position, from)) > kMaxStep) return count;
		for (unsigned g = 0; g < course.gateCount; g++) {
			const Gate& gate = course.gates[g];
			const Piece& piece = course.pieces[gate.piece];
			if (!Eligible(piece, frame)) continue;
			int direction = Crossing(gate, from, frame.position);
			if (!direction) continue;
			PieceState& ps = s.pieces[gate.piece];
			Result r; r.piece = gate.piece; r.total = piece.steps;
			switch (piece.kind) {
			case Kind::Hoops:
			case Kind::Pylons: {
				bool pylons = piece.kind == Kind::Pylons;
				//a pylon is rounded the race's way only, a hoop either way
				if (pylons && !gate.cut && direction < 0) break;
				if (gate.cut) {
					if (!ps.running) break;
					ps.running = false;
					r.event = Event::CourseVoid;
					r.cutPylon = gate.order + 1u;
					emit(r);
					break;
				}
				//a pylon race's first gate is both start and finish, it ends a full lap and starts the next
				if (gate.order == 0) {
					if (pylons && ps.running && ps.next == piece.steps) {
						r.event = Event::CourseFinish;
						r.seconds = frame.time - ps.start;
						r.step = r.total;
						emit(r);
					}
					ps.running = true;
					ps.next = 1;
					ps.start = ps.last = frame.time;
					Result started = r;
					started.event = Event::CourseStart;
					started.step = 1;
					emit(started);
					break;
				}
				if (!ps.running || gate.order != ps.next) break;
				ps.next++;
				ps.last = frame.time;
				r.step = ps.next;
				r.seconds = frame.time - ps.start;
				if (!pylons && ps.next == piece.steps) {
					ps.running = false;
					r.event = Event::CourseFinish;
				}
				else r.event = Event::CourseStep;
				emit(r);
				break;
			}
			case Kind::Through:
				if (ps.entered >= 0 && ps.entered != gate.order) {
					ps.entered = -1;
					r.event = Event::Pass;
					emit(r);
				}
				else {
					ps.entered = gate.order;
					ps.enteredAt = frame.time;
				}
				break;
			case Kind::KnifeEdge:
				if (std::fabs(frame.up.z) > kKnifeEdgeUp) break;
				r.event = Event::Pass;
				emit(r);
				break;
			case Kind::Ring:
				if (!frame.airborne) break;
				r.event = Event::Pass;
				emit(r);
				break;
			case Kind::Trucks:
				if (frame.airborne) ps.trucks++;
				break;
			default:
				r.event = Event::Pass;
				emit(r);
				break;
			}
		}
		return count;
	}
}
