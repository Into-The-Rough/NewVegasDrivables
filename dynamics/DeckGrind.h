#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "PluginWord.h"

//authored rails a skateboard locks onto from the air: a rail is a straight line along the top of what is ground.
//positions are game units, speeds metres a second
namespace DeckGrind {
	constexpr float kUnitsPerMetre = 70.0f;
	constexpr float kGravity = 9.81f;
	constexpr unsigned kMaxRails = 64;
	constexpr unsigned kNameSize = 32;

	constexpr float kMinLength = 8.0f;
	constexpr float kMaxLength = 20000.0f;
	//sine of the steepest slope a rail may take
	constexpr float kMaxSlope = 0.8f;

	//horizontal units from the board to the line, and how far over or under its top the board may meet it
	constexpr float kSnapDistance = 36.0f;
	constexpr float kSnapAbove = 42.0f;
	constexpr float kSnapBelow = 4.0f;
	constexpr float kMinEntrySpeed = 1.5f;
	//m/s the board may still rise off the rail's slope and land on it
	constexpr float kEntryRise = 0.5f;
	//seconds a board that has left the air may still take a rail, its wheel probes find a bar before it comes down to it
	constexpr float kAirMemory = 0.25f;
	//units the wheels stand clear of what is under them before the board is in the air, its springs travel 2
	constexpr float kAirClearance = 6.0f;
	//cosine of the widest nose to rail angle that rides on the trucks, wider slides on the deck
	constexpr float kFiftyFiftyCos = 0.7071f;
	//units the wheel bottoms hang under a rail's top: a 50-50 sits on the truck hangers between the wheels, a boardslide
	//on the deck's underside between the trucks
	constexpr float kTruckDepth = 1.29f;
	constexpr float kDeckDepth = 4.65f;

	//m/s2 of drag on a level rail, trucks slide easier than the deck. a twenty metre rail is ridden out from 4.5 m/s
	//on the trucks and from 6 on the deck
	constexpr float kFiftyFiftyFriction = 0.5f;
	constexpr float kBoardslideFriction = 0.9f;
	constexpr float kDropSpeed = 0.8f;
	//a rail starting this close to the one being left and within about 32 degrees of its line takes the board on,
	//a handrail's kink from its landing to the flight is 25 to 30
	constexpr float kHandoverGap = 6.0f;
	//units from a rail inside which a board is told how to grind
	constexpr float kHintReach = 2000.0f;
	constexpr float kHandoverCos = 0.85f;
	constexpr float kLockoutSeconds = 0.5f;

	//1/s the body is pulled onto the line, capped in m/s
	constexpr float kHoldGain = 10.0f;
	constexpr float kHoldMostCorrection = 3.0f;
	//units off the line that mean the board was knocked or moved off it
	constexpr float kLostDistance = 64.0f;
	//rad/s of turn for a radian of attitude error, 1/s the spin is drawn to it, rad/s cap
	constexpr float kTurnGain = 8.0f;
	constexpr float kSpinHold = 12.0f;
	constexpr float kMaxSpin = 6.0f;

	struct Vec {
		float x = 0, y = 0, z = 0;
	};

	inline Vec Add(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

	inline Vec Sub(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

	inline Vec Scale(Vec a, float s) { return {a.x * s, a.y * s, a.z * s}; }

	inline float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

	inline Vec Cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

	inline float Length(Vec a) { return std::sqrt(Dot(a, a)); }

	inline bool Finite(Vec a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }

	inline bool Normalise(Vec& v)
	{
		float length = Length(v);
		if (!std::isfinite(length) || length < 1e-5f) return false;
		v = Scale(v, 1 / length);
		return true;
	}

	struct Rail {
		char name[kNameSize] = {};
		Vec a, b, dir;
		float length = 0;
	};

	struct RailSet {
		char plugin[64] = {};
		unsigned world = 0;
		Rail rails[kMaxRails];
		unsigned count = 0;
	};

	enum class Kind : uint8_t {
		FiftyFifty,
		Boardslide
	};

	enum class Exit : uint8_t {
		None,
		End,
		Jump,
		Slow,
		Lost,
		Interrupted
	};

	struct Grind {
		bool active = false;
		unsigned rail = 0;
		Kind kind = Kind::FiftyFifty;
		//units from the rail's first point, m/s along its direction
		float along = 0;
		float speed = 0;
		float seconds = 0;
		float distance = 0;
		unsigned handovers = 0;
	};

	struct State {
		Grind grind;
		float clock = 0;
		float airUntil = 0;
		float lockedUntil[kMaxRails] = {};
	};

	inline const char* KindName(Kind kind) { return kind == Kind::Boardslide ? "boardslide" : "50-50"; }

	inline const char* ExitName(Exit exit)
	{
		switch (exit) {
			case Exit::End: return "end";
			case Exit::Jump: return "jump";
			case Exit::Slow: return "slow";
			case Exit::Lost: return "lost";
			case Exit::Interrupted: return "interrupted";
			default: return "none";
		}
	}

	//null when the rail is fine, otherwise why it is not
	inline const char* MakeRail(const char* name, Vec a, Vec b, Rail& out)
	{
		if (!Finite(a) || !Finite(b)) return "not a number";
		Vec span = Sub(b, a);
		float length = Length(span);
		if (!(length >= kMinLength)) return "too short";
		if (length > kMaxLength) return "too long";
		Vec dir = Scale(span, 1 / length);
		if (std::fabs(dir.z) > kMaxSlope) return "too steep";
		out = Rail();
		std::snprintf(out.name, sizeof(out.name), "%s", name ? name : "");
		out.a = a;
		out.b = b;
		out.dir = dir;
		out.length = length;
		return nullptr;
	}

	//"DRV_GRIND 1", "world <plugin> <hex low id>", then "rail <name> x0 y0 z0 x1 y1 z1" lines. a bad header or world
	//fails the file, a bad rail is passed to reject(line, why) and left out
	template<class Reject>
	inline bool Parse(const char* text, RailSet& set, char* error, size_t errorSize, Reject&& reject)
	{
		set = RailSet();
		auto fail = [&](unsigned line, const char* what) {
			if (error && errorSize) std::snprintf(error, errorSize, "line %u: %s", line, what);
			return false;
		};
		if (!text) return fail(0, "empty");
		unsigned line = 0;
		bool header = false;
		const char* cursor = text;
		char buffer[256];
		while (cursor && *cursor) {
			const char* start = cursor;
			const char* end = std::strchr(start, '\n');
			size_t length = end ? (size_t)(end - start) : std::strlen(start);
			cursor = end ? end + 1 : nullptr;
			line++;
			if (length >= sizeof(buffer)) {
				if (!header) return fail(line, "line too long");
				reject(line, "line too long");
				continue;
			}
			std::memcpy(buffer, start, length);
			buffer[length] = 0;
			if (length && buffer[length - 1] == '\r') buffer[--length] = 0;
			char key[16] = {};
			int used = 0;
			if (std::sscanf(buffer, "%15s%n", key, &used) != 1 || key[0] == '#') continue;
			const char* rest = buffer + used;
			if (!header) {
				int version = 0;
				if (std::strcmp(key, "DRV_GRIND") || std::sscanf(rest, "%d", &version) != 1 || version != 1)
					return fail(line, "expected DRV_GRIND 1");
				header = true;
			} else if (!std::strcmp(key, "world")) {
				char plugin[64] = {};
				unsigned low = 0;
				const char* after = Drivables::PluginWord::Read(rest, plugin, sizeof(plugin));
				if (!after || std::sscanf(after, "%x", &low) != 1 || !low || low > 0xFFFFFF) return fail(line, "bad world");
				std::memcpy(set.plugin, plugin, sizeof(plugin));
				set.world = low;
			} else if (!std::strcmp(key, "rail")) {
				char name[kNameSize] = {};
				Vec a, b;
				char extra[2] = {};
				int fields = std::sscanf(rest, "%31s %f %f %f %f %f %f %1s", name, &a.x, &a.y, &a.z, &b.x, &b.y, &b.z, extra);
				if (fields != 7) {
					reject(line, "expected rail <name> x0 y0 z0 x1 y1 z1");
					continue;
				}
				if (set.count >= kMaxRails) {
					reject(line, "too many rails");
					continue;
				}
				if (const char* why = MakeRail(name, a, b, set.rails[set.count])) {
					reject(line, why);
					continue;
				}
				set.count++;
			} else reject(line, "unknown key");
		}
		if (!header) return fail(line, "empty");
		if (!set.world) return fail(line, "no world");
		return true;
	}

	//the point measured against the rail by its horizontal position: the share along the rail, the rail point under it,
	//its horizontal offset from that point and its height over it
	struct Probe {
		float t = 0, along = 0, offset = 0, height = 0;
		Vec under, side;
	};

	inline Probe Measure(const Rail& rail, Vec point)
	{
		Probe p;
		Vec span = Sub(rail.b, rail.a);
		float flat = span.x * span.x + span.y * span.y;
		if (!(flat > 1e-6f)) return p;
		p.t = ((point.x - rail.a.x) * span.x + (point.y - rail.a.y) * span.y) / flat;
		p.along = p.t * rail.length;
		p.under = Add(rail.a, Scale(span, p.t));
		p.side = {point.x - p.under.x, point.y - p.under.y, 0};
		p.offset = std::sqrt(p.side.x * p.side.x + p.side.y * p.side.y);
		p.height = point.z - p.under.z;
		return p;
	}

	//some rail's nearest point lies within reach of the point on the ground plan
	inline bool Near(const RailSet& set, Vec point, float reach)
	{
		if (!Finite(point) || !(reach > 0)) return false;
		for (unsigned i = 0; i < set.count; i++) {
			const Rail& rail = set.rails[i];
			float t = Measure(rail, point).t;
			Vec under = Add(rail.a, Scale(Sub(rail.b, rail.a), t < 0 ? 0 : t > 1.0f ? 1.0f
																					: t));
			float dx = point.x - under.x, dy = point.y - under.y;
			if (dx * dx + dy * dy <= reach * reach) return true;
		}
		return false;
	}

	struct Entry {
		bool ok = false;
		unsigned rail = 0;
		Kind kind = Kind::FiftyFifty;
		float along = 0, speed = 0, angle = 0, miss = 0;
	};

	//units the board sits down onto a rail from where its wheels would stand on it. clearance is how far the hull's
	//floor stands over where the wheels meet what they roll on, the hull goes no deeper than the rail's top
	inline float Sink(Kind kind, float clearance)
	{
		float depth = kind == Kind::Boardslide ? kDeckDepth : kTruckDepth;
		if (!(clearance > 0)) return 0;
		return depth < clearance ? depth : clearance;
	}

	//units more the board is drawn sunk than its hull can go: a hull's floor stops on the rail's top with the deck's
	//underside still over it
	inline float Drawn(Kind kind, float clearance)
	{
		float depth = kind == Kind::Boardslide ? kDeckDepth : kTruckDepth;
		return depth - Sink(kind, clearance);
	}

	//seconds the drawing takes to sink onto a rail and to rise off it
	constexpr float kDrawnSettle = 0.08f;

	inline float SettleDrawn(float drawn, float target, float dt)
	{
		if (!std::isfinite(dt) || !(dt > 0) || !std::isfinite(target)) return drawn;
		float next = drawn + (target - drawn) * (1.0f - std::exp(-dt / kDrawnSettle));
		return std::fabs(target - next) < 0.01f ? target : next;
	}

	//the part of the board that rides the rail, up the deck from where its wheels meet what they roll on
	inline Vec Seat(Vec contact, Vec up, Kind kind, float clearance) { return Add(contact, Scale(up, Sink(kind, clearance))); }

	inline Kind KindFor(const Rail& rail, Vec nose, Vec velocity)
	{
		Vec flat = {nose.x, nose.y, 0};
		if (!Normalise(flat)) {
			flat = {velocity.x, velocity.y, 0};
			if (!Normalise(flat)) return Kind::FiftyFifty;
		}
		Vec line = {rail.dir.x, rail.dir.y, 0};
		if (!Normalise(line)) return Kind::FiftyFifty;
		return std::fabs(Dot(flat, line)) >= kFiftyFiftyCos ? Kind::FiftyFifty : Kind::Boardslide;
	}

	//which side of a board lying across its rail leads the slide: 1 its right, -1 its left, 0 a board along its rail
	inline int Leading(const Rail& rail, const Grind& g, Vec left)
	{
		if (!g.active || g.kind != Kind::Boardslide || !Finite(left)) return 0;
		return Dot(left, rail.dir) * (g.speed < 0 ? -1.0f : 1.0f) > 0 ? -1 : 1;
	}

	//contact is where the board's wheels meet what they roll on, velocity its world velocity, nose and up its forward
	//and deck axes, clearance its hull's floor over the contact. the rail nearest the part of the board that would
	//ride it, that the board is coming down onto, moving along, and not locked out of
	inline Entry FindEntry(const RailSet& set, const State& s, Vec contact, Vec velocity, Vec nose, Vec up, float clearance,
		float dt)
	{
		Entry best;
		if (!Finite(contact) || !Finite(velocity) || !Finite(nose) || !Finite(up) || !(dt > 0) || dt > 0.2f) return best;
		Vec travel = Scale(velocity, kUnitsPerMetre * dt);
		unsigned count = set.count < kMaxRails ? set.count : kMaxRails;
		for (unsigned i = 0; i < count; i++) {
			if (s.clock < s.lockedUntil[i]) continue;
			const Rail& rail = set.rails[i];
			Kind kind = KindFor(rail, nose, velocity);
			Vec seat = Seat(contact, up, kind, clearance);
			Probe now = Measure(rail, seat);
			if (now.t < 0 || now.t > 1 || now.offset > kSnapDistance || now.height > kSnapAbove) continue;
			if (now.height < -kSnapBelow && Measure(rail, Sub(seat, travel)).height < -kSnapBelow) continue;
			float speed = Dot(velocity, rail.dir);
			if (std::fabs(speed) < kMinEntrySpeed) continue;
			if (velocity.z - speed * rail.dir.z > kEntryRise) continue;
			float miss = std::sqrt(now.offset * now.offset + now.height * now.height);
			if (best.ok && miss >= best.miss) continue;
			best.ok = true;
			best.rail = i;
			best.along = now.along;
			best.speed = speed;
			best.miss = miss;
			best.kind = kind;
			Vec flat = {velocity.x, velocity.y, 0}, line = {rail.dir.x, rail.dir.y, 0};
			best.angle = Normalise(flat) && Normalise(line) ? std::acos(std::fmin(1.0f, std::fabs(Dot(flat, line)))) : 0;
		}
		return best;
	}

	inline void Begin(State& s, const Entry& entry)
	{
		if (!entry.ok) return;
		s.grind = Grind();
		s.grind.active = true;
		s.grind.rail = entry.rail;
		s.grind.kind = entry.kind;
		s.grind.along = entry.along;
		s.grind.speed = entry.speed;
	}

	inline void Finish(State& s)
	{
		if (!s.grind.active) return;
		if (s.grind.rail < kMaxRails) s.lockedUntil[s.grind.rail] = s.clock + kLockoutSeconds;
		s.grind.active = false;
	}

	inline void Frame(State& s, float dt, bool airborne)
	{
		if (std::isfinite(dt) && dt > 0) s.clock += dt;
		if (airborne) s.airUntil = s.clock + kAirMemory;
	}

	inline bool InReach(const State& s) { return s.clock < s.airUntil; }

	//a low ollie never leaves the reach of the wheel probes, the gap under the wheels is what says it left the ground
	inline bool Clear(float contact, float ground) { return std::isfinite(contact) && std::isfinite(ground) && contact - ground > kAirClearance; }

	//the rail whose end meets this one's at the board's leaving end and carries on its line, its speed and position set
	inline bool Handover(const RailSet& set, State& s, float overshoot)
	{
		Grind& g = s.grind;
		const Rail& rail = set.rails[g.rail];
		float sign = g.speed >= 0 ? 1.0f : -1.0f;
		Vec end = sign > 0 ? rail.b : rail.a;
		Vec travel = Scale(rail.dir, sign);
		float bestGap = kHandoverGap;
		int next = -1;
		bool fromStart = true;
		unsigned count = set.count < kMaxRails ? set.count : kMaxRails;
		for (unsigned i = 0; i < count; i++) {
			if (i == g.rail) continue;
			const Rail& other = set.rails[i];
			float gapA = Length(Sub(other.a, end)), gapB = Length(Sub(other.b, end));
			float inA = Dot(other.dir, travel), inB = -inA;
			if (gapA <= bestGap && inA >= kHandoverCos) {
				bestGap = gapA;
				next = (int)i;
				fromStart = true;
			}
			if (gapB <= bestGap && inB >= kHandoverCos) {
				bestGap = gapB;
				next = (int)i;
				fromStart = false;
			}
		}
		if (next < 0) return false;
		const Rail& other = set.rails[next];
		float speed = std::fabs(g.speed);
		if (overshoot > other.length) overshoot = other.length;
		g.rail = (unsigned)next;
		g.speed = fromStart ? speed : -speed;
		g.along = fromStart ? overshoot : other.length - overshoot;
		g.handovers++;
		return true;
	}

	//a frame on the rail: gravity along it and friction against the slide, off the end onto the next rail or away,
	//and dropped once too slow
	inline Exit Advance(const RailSet& set, State& s, float dt)
	{
		Grind& g = s.grind;
		if (!g.active) return Exit::None;
		if (g.rail >= set.count || g.rail >= kMaxRails || !std::isfinite(g.speed) || !std::isfinite(g.along)) {
			Finish(s);
			return Exit::Lost;
		}
		if (!std::isfinite(dt) || !(dt > 0) || dt > 0.2f) return Exit::None;
		const Rail& rail = set.rails[g.rail];
		float before = g.speed;
		float slide = (g.kind == Kind::Boardslide ? kBoardslideFriction : kFiftyFiftyFriction)
			* std::sqrt(1.0f - rail.dir.z * rail.dir.z) * dt;
		float speed = before - kGravity * rail.dir.z * dt;
		speed = std::fabs(speed) <= slide ? 0 : speed - (speed > 0 ? slide : -slide);
		float step = 0.5f * (before + speed) * dt * kUnitsPerMetre;
		g.speed = speed;
		g.along += step;
		g.seconds += dt;
		g.distance += std::fabs(step);
		//only the end it travels toward lets the board go, one just handed on can still be short of the next start
		float overshoot = g.speed >= 0 ? g.along - rail.length : -g.along;
		if (overshoot > 0) {
			if (!Handover(set, s, overshoot)) {
				Finish(s);
				return Exit::End;
			}
		}
		if (std::fabs(g.speed) < kDropSpeed) {
			Finish(s);
			return Exit::Slow;
		}
		return Exit::None;
	}

	//world m/s for the body: along the rail at the grind's speed, pulled onto the line, and the frame's gravity paid
	inline Vec HoldVelocity(const Rail& rail, const Grind& g, const Probe& at, float dt)
	{
		Vec velocity = Scale(rail.dir, g.speed);
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		Vec correction = Scale(Vec{-at.side.x, -at.side.y, -at.height}, kHoldGain / kUnitsPerMetre);
		float size = Length(correction);
		if (size > kHoldMostCorrection) correction = Scale(correction, kHoldMostCorrection / size);
		if (!Finite(correction)) correction = Vec();
		velocity = Add(velocity, correction);
		velocity.z += 0.5f * kGravity * dt;
		return velocity;
	}

	//the deck's up square to the rail and level across it
	inline Vec RailUp(const Rail& rail)
	{
		Vec up = Sub(Vec{0, 0, 1}, Scale(rail.dir, rail.dir.z));
		if (!Normalise(up)) up = {0, 0, 1};
		return up;
	}

	//nose, left and up are the body's axes in the world, spin its angular velocity. returns the spin to set: the deck
	//turned onto the rail's up with its nose along the rail for a 50-50 or square across it for a boardslide,
	//whichever end of the board is nearer
	inline Vec HoldSpin(const Rail& rail, Kind kind, Vec nose, Vec left, Vec up, Vec spin, float dt)
	{
		if (!Finite(nose) || !Finite(left) || !Finite(up) || !Finite(spin) || !(dt > 0) || dt > 0.2f) return spin;
		Vec railUp = RailUp(rail);
		Vec line = kind == Kind::FiftyFifty ? rail.dir : Cross(railUp, rail.dir);
		if (!Normalise(line)) return spin;
		if (Dot(line, nose) < 0) line = Scale(line, -1);
		Vec side = Cross(railUp, line);
		Vec error = Scale(Add(Add(Cross(nose, line), Cross(left, side)), Cross(up, railUp)), 0.5f);
		Vec target = Scale(error, kTurnGain);
		float rate = Length(target);
		if (rate > kMaxSpin) target = Scale(target, kMaxSpin / rate);
		float blend = 1.0f - std::exp(-kSpinHold * dt);
		return Add(spin, Scale(Sub(target, spin), blend));
	}
}
