#pragma once

#include <cmath>

//a ride's steadied frame. the rider keeps the deck's yaw and its place across the ground and takes its height and tilt
//through slow trackers held within reach of the deck, the camera anchor takes a softer height and looks along the travel line
namespace SteadyFrameCore {
	//rad/s, natural frequency of the trackers. slopes and leans slower than this are followed in full, jolts above it are not
	constexpr float kHeightFrequency = 6.0f;
	constexpr float kTiltFrequency = 6.0f;
	constexpr float kCameraHeightFrequency = 6.0f;
	//in the air the board flies a smooth arc. 1/s the rider's height offset closes at, the camera keeps a looser tracker
	constexpr float kAirCatch = 20.0f;
	constexpr float kCameraAirHeightFrequency = 15.0f;
	//seconds, a last low pass over the grounded trackers that takes the frame to frame rattle out
	constexpr float kSettle = 0.05f;
	//units and radians the rider's frame may sit off the deck, the reach of the leg ik
	constexpr float kRiderHeightReach = 5.0f;
	constexpr float kRiderTiltReach = 10.0f * 0.01745329f;
	constexpr float kCameraHeightReach = 40.0f;
	//degrees of a slope the camera pitches with. a road's is followed, a steeper face is let go of by kCameraPitchGone and
	//a ramp is watched level: pitched up it, the orbit drops low and close behind the ride
	constexpr float kCameraPitchReach = 25.0f, kCameraPitchGone = 50.0f;
	//the up's vertical part down to which a ride leans as a road asks, and from which it stands on a ramp's face
	constexpr float kRoadUp = 0.90f, kRampUp = 0.70f;
	//rad/s, the most the camera heading swings, coming round behind a ride that has turned round
	constexpr float kHeadingSwing = 3.5f;
	//1/s, how fast the camera heading closes on the travel line at full speed
	constexpr float kHeadingRate = 4.0f;
	//units/s of planar speed under which the heading holds, and from which it follows at the full rate
	constexpr float kHoldSpeed = 35.0f;
	constexpr float kFullSpeed = 210.0f;
	//the share of a ride's motion that runs across the ground under which the line holds, and from which it is followed
	//in full. up a wall or through a vertical air what crosses the ground is a remnant of the motion
	constexpr float kHoldFlat = 0.35f, kFullFlat = 0.70f;
	//the share of its speed a ride moves along its nose before it leads with it, or against it before it rolls backwards
	constexpr float kLeadShare = 0.25f;
	//radians, a swing within this of a half turn goes the way the nose came round
	constexpr float kSwingCommit = 0.34906585f;
	//units moved in one frame that count as a teleport
	constexpr float kSnapDistance = 150.0f;
	//seconds, a longer frame starts the frame afresh
	constexpr float kLongFrame = 0.25f;
	constexpr float kSubStep = 1.0f / 240.0f;

	//degrees of pitch the camera takes from a surface's
	inline float CameraPitch(float degrees)
	{
		if (!std::isfinite(degrees)) return 0;
		float steep = std::fabs(degrees);
		if (steep <= kCameraPitchReach) return degrees;
		if (steep >= kCameraPitchGone) return 0;
		return degrees * (kCameraPitchReach / steep) * (kCameraPitchGone - steep) / (kCameraPitchGone - kCameraPitchReach);
	}

	//0 on a road, 1 on a ramp's face: the share of its height a ride's top stands off the upright over its wheels
	inline float RampLean(float upZ)
	{
		if (!std::isfinite(upZ)) return 0;
		float lean = (kRoadUp - upZ) / (kRoadUp - kRampUp);
		if (lean < 0) return 0;
		return lean > 1 ? 1 : lean;
	}

	struct Vec {
		float x = 0, y = 0, z = 0;
	};

	//world = rotation * local, rows first. column 0 is the nose, column 2 the up
	struct Frame {
		Vec position;
		float rotation[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
	};

	struct Input {
		Frame raw;
		//the ride's own heading, clockwise from +y, the camera starts on it
		float heading = 0;
		//game units a second across the ground
		float travelX = 0, travelY = 0;
		bool airborne = false;
		float dt = 0;
	};

	struct Track {
		float value = 0, rate = 0, settled = 0;
	};

	struct TiltTrack {
		Vec value, rate, settled;
	};

	struct State {
		bool primed = false;
		Vec position, up;
		float travelX = 0, travelY = 0;
		Track height, cameraHeight;
		TiltTrack tilt;
		float heading = 0;
		//the levelled nose's heading, and how far round from the camera heading it has come, unwrapped
		float facing = 0, lead = 0;
		bool backwards = false;
	};

	struct Output {
		Frame rider;
		//rotation taking the deck's tilt onto the rider's, applied on the world side of the deck's rotation
		float lean[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
		float riderLift = 0, cameraLift = 0;
		Vec camera;
		float heading = 0, cameraRise = 0;
		bool snapped = false;
	};

	inline bool Finite(float v) { return std::isfinite(v); }

	inline bool Finite(const Vec& v) { return Finite(v.x) && Finite(v.y) && Finite(v.z); }

	inline float Dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

	inline float Length(const Vec& v) { return std::sqrt(Dot(v, v)); }

	inline Vec Cross(const Vec& a, const Vec& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

	inline Vec Add(const Vec& a, const Vec& b, float s = 1) { return {a.x + b.x * s, a.y + b.y * s, a.z + b.z * s}; }

	inline Vec Scaled(const Vec& v, float s) { return {v.x * s, v.y * s, v.z * s}; }

	inline Vec Column(const float m[3][3], int c) { return {m[0][c], m[1][c], m[2][c]}; }

	inline Vec Normalised(const Vec& v, const Vec& fallback)
	{
		float length = Length(v);
		return length > 1e-6f ? Scaled(v, 1.0f / length) : fallback;
	}

	inline float Wrap(float a)
	{
		while (a > 3.14159265f) a -= 6.2831853f;
		while (a < -3.14159265f) a += 6.2831853f;
		return a;
	}

	inline float Angle(const Vec& a, const Vec& b) { return std::atan2(Length(Cross(a, b)), Dot(a, b)); }

	inline void Multiply(const float a[3][3], const float b[3][3], float out[3][3])
	{
		float m[3][3];
		for (int i = 0; i < 3; i++)
			for (int j = 0; j < 3; j++) m[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
		for (int i = 0; i < 3; i++)
			for (int j = 0; j < 3; j++) out[i][j] = m[i][j];
	}

	inline void AxisAngle(const Vec& axis, float angle, float out[3][3])
	{
		float c = std::cos(angle), s = std::sin(angle), t = 1 - c;
		const Vec& a = axis;
		out[0][0] = t * a.x * a.x + c;
		out[0][1] = t * a.x * a.y - s * a.z;
		out[0][2] = t * a.x * a.z + s * a.y;
		out[1][0] = t * a.x * a.y + s * a.z;
		out[1][1] = t * a.y * a.y + c;
		out[1][2] = t * a.y * a.z - s * a.x;
		out[2][0] = t * a.x * a.z - s * a.y;
		out[2][1] = t * a.y * a.z + s * a.x;
		out[2][2] = t * a.z * a.z + c;
	}

	//the shortest turn taking unit from onto unit to, a half turn goes about across
	inline void Align(const Vec& from, const Vec& to, const Vec& across, float out[3][3])
	{
		Vec axis = Cross(from, to);
		float angle = std::atan2(Length(axis), Dot(from, to));
		axis = Normalised(axis, Normalised(across, {1, 0, 0}));
		AxisAngle(axis, angle, out);
	}

	//unit to drawn back to within reach radians of unit from
	inline Vec Within(const Vec& from, const Vec& to, float reach)
	{
		float angle = Angle(from, to);
		if (!(angle > reach)) return to;
		Vec side = Normalised(Add(to, from, -Dot(from, to)), Normalised(Cross(from, {1, 0, 0}), {0, 1, 0}));
		return Add(Scaled(from, std::cos(reach)), side, std::sin(reach));
	}

	inline float NoseHeading(const float m[3][3], float fallback)
	{
		float x = m[0][0], y = m[1][0];
		return x * x + y * y > 0.0025f ? std::atan2(x, y) : fallback;
	}

	inline void Flat(const float raw[3][3], float out[3][3])
	{
		float level[3][3];
		Align(Column(raw, 2), {0, 0, 1}, Column(raw, 0), level);
		Multiply(level, raw, out);
	}

	//heading of the nose once the frame is stood upright, a nose up a wall still has one
	inline float Facing(const float raw[3][3], float fallback)
	{
		float flat[3][3];
		Flat(raw, flat);
		return NoseHeading(flat, fallback);
	}

	//the rotation levelled and turned to face heading, keeping its own axis convention
	inline void Levelled(const float raw[3][3], float heading, float out[3][3])
	{
		float flat[3][3];
		Flat(raw, flat);
		float turn = Wrap(heading - NoseHeading(flat, heading));
		float yaw[3][3];
		//heading runs clockwise from +y, a turn about +z runs the other way
		AxisAngle({0, 0, 1}, -turn, yaw);
		Multiply(yaw, flat, out);
	}

	//critically damped second order tracker that follows a steady ramp without lag, then the settle pass carried at its rate
	inline void Advance(Track& t, float target, float frequency, float settle, float h)
	{
		float e = target - t.value;
		t.rate += frequency * frequency * e * h;
		t.value += (t.rate + 2 * frequency * e) * h;
		float carried = t.settled + t.rate * h;
		t.settled = carried + (t.value - carried) * settle;
	}

	inline void Hold(Track& t, float target, float reach)
	{
		float off = t.value - target;
		if (off > reach) {
			t.value = target + reach;
			if (t.rate > 0) t.rate = 0;
		} else if (off < -reach) {
			t.value = target - reach;
			if (t.rate < 0) t.rate = 0;
		}
		off = t.settled - target;
		if (off > reach) t.settled = target + reach;
		else if (off < -reach) t.settled = target - reach;
	}

	//the tracker rides the target at its own rise, its offset closing at catch
	inline void Carry(Track& t, float target, float rise, float h)
	{
		float off = (t.settled - (target - rise * h)) * std::exp(-kAirCatch * h);
		t = {target + off, rise, target + off};
	}

	inline void Reset(Track& t, float value) { t = {value, 0, value}; }

	inline bool Valid(const Input& in)
	{
		if (!Finite(in.raw.position) || !Finite(in.heading) || !Finite(in.travelX) || !Finite(in.travelY) || !Finite(in.dt) || !(in.dt > 0)) return false;
		for (int i = 0; i < 3; i++)
			for (int j = 0; j < 3; j++)
				if (!Finite(in.raw.rotation[i][j])) return false;
		float up = Length(Column(in.raw.rotation, 2));
		return up > 0.9f && up < 1.1f;
	}

	inline void Snap(State& s, const Input& in, const Vec& up)
	{
		s.primed = true;
		s.position = in.raw.position;
		s.up = up;
		s.travelX = in.travelX;
		s.travelY = in.travelY;
		Reset(s.height, in.raw.position.z);
		Reset(s.cameraHeight, in.raw.position.z);
		s.tilt = {up, {}, up};
		s.heading = Wrap(in.heading);
		s.facing = Facing(in.raw.rotation, s.heading);
		s.lead = Wrap(s.facing - s.heading);
		s.backwards = false;
	}

	//false leaves the state and out alone, the caller keeps the deck's own frame for that step
	inline bool Step(State& s, const Input& in, Output& out)
	{
		if (!Valid(in)) return false;
		Vec up = Normalised(Column(in.raw.rotation, 2), {0, 0, 1});
		Vec moved = Add(in.raw.position, s.position, -1);
		bool snap = !s.primed || in.dt > kLongFrame || Length(moved) > kSnapDistance;
		if (snap) Snap(s, in, up);
		else {
			int steps = (int)std::ceil(in.dt / kSubStep);
			float h = in.dt / steps;
			float cameraFrequency = in.airborne ? kCameraAirHeightFrequency : kCameraHeightFrequency;
			float settle = 1.0f - std::exp(-h / kSettle);
			float facing = Facing(in.raw.rotation, s.facing), rise = moved.z / in.dt;
			s.lead += Wrap(facing - s.facing);
			s.facing = facing;
			Vec nose = Column(in.raw.rotation, 0);
			for (int i = 1; i <= steps; i++) {
				float f = (float)i / steps;
				float z = s.position.z + moved.z * f;
				Vec target = Normalised(Add(Scaled(s.up, 1 - f), up, f), up);
				if (in.airborne) Carry(s.height, z, moved.z / in.dt, h);
				else Advance(s.height, z, kHeightFrequency, settle, h);
				Hold(s.height, z, kRiderHeightReach);
				Advance(s.cameraHeight, z, cameraFrequency, settle, h);
				Hold(s.cameraHeight, z, kCameraHeightReach);
				TiltTrack& t = s.tilt;
				Vec e = Add(target, t.value, -1);
				t.rate = Add(t.rate, e, kTiltFrequency * kTiltFrequency * h);
				t.value = Normalised(Add(t.value, Add(t.rate, e, 2 * kTiltFrequency), h), target);
				Vec held = Within(target, t.value, kRiderTiltReach);
				if (held.x != t.value.x || held.y != t.value.y || held.z != t.value.z) {
					Vec away = Normalised(Add(t.value, target, -1), {});
					float outward = Dot(t.rate, away);
					if (outward > 0) t.rate = Add(t.rate, away, -outward);
					t.value = held;
				}
				Vec carried = Add(t.settled, t.rate, h);
				t.settled = Within(target, Normalised(Add(carried, Add(t.value, carried, -1), settle), t.value), kRiderTiltReach);
				float vx = s.travelX + (in.travelX - s.travelX) * f, vy = s.travelY + (in.travelY - s.travelY) * f;
				float speed = std::sqrt(vx * vx + vy * vy);
				float share = (speed - kHoldSpeed) / (kFullSpeed - kHoldSpeed);
				if (share > 0) {
					if (share > 1) share = 1;
					float whole = std::sqrt(speed * speed + rise * rise);
					float flat = (speed / whole - kHoldFlat) / (kFullFlat - kHoldFlat);
					if (flat < 1) share *= flat > 0 ? flat : 0;
					//which end leads is read along the nose itself, its line across the ground is lost on a steep face
					float along = (vx * nose.x + vy * nose.y + rise * nose.z) / whole;
					if (along > kLeadShare) s.backwards = false;
					else if (along < -kLeadShare) s.backwards = true;
					float line = std::atan2(vx, vy);
					float turn = Wrap(line - s.heading);
					//a ride rolling backwards keeps the camera on the end of the line it already faces, one that has
					//turned round and leads with its nose again brings the camera round behind it
					if (s.backwards) {
						if (turn > 1.5707963f) turn -= 3.14159265f;
						else if (turn < -1.5707963f) turn += 3.14159265f;
					} else if (std::fabs(turn) > 3.14159265f - kSwingCommit && std::fabs(s.lead) > 1.5707963f && (turn > 0) != (s.lead > 0))
						turn += s.lead > 0 ? 6.2831853f : -6.2831853f;
					float step = turn * (1.0f - std::exp(-kHeadingRate * share * h)), most = kHeadingSwing * h;
					if (step > most) step = most;
					else if (step < -most) step = -most;
					s.heading = Wrap(s.heading + step);
					s.lead -= step;
				}
			}
			while (s.lead > 4.712389f) s.lead -= 6.2831853f;
			while (s.lead < -4.712389f) s.lead += 6.2831853f;
			s.position = in.raw.position;
			s.up = up;
			s.travelX = in.travelX;
			s.travelY = in.travelY;
		}
		out.snapped = snap;
		Vec lean = snap ? up : s.tilt.settled;
		Align(up, lean, Column(in.raw.rotation, 0), out.lean);
		Multiply(out.lean, in.raw.rotation, out.rider.rotation);
		out.riderLift = s.height.settled - in.raw.position.z;
		out.cameraLift = s.cameraHeight.settled - in.raw.position.z;
		out.rider.position = {in.raw.position.x, in.raw.position.y, s.height.settled};
		out.camera = {in.raw.position.x, in.raw.position.y, s.cameraHeight.settled};
		out.heading = s.heading;
		out.cameraRise = s.cameraHeight.rate;
		return true;
	}
}
