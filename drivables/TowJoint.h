#pragma once
#include <cmath>

typedef unsigned char UInt8;
typedef unsigned long UInt32;

class TESObjectREFR;
class NiAVObject;
class hkpRigidBody;

//one tow coupling: hull and mount poses, the impulse-pair spring at the coupler with its axle law and
//travel stops, and the drawn trailer's presentation. it knows nothing of who drives or how pairs are kept

namespace Drivables {
	struct Config;
}

namespace Drivables::TowJoint {
	constexpr float kDegrees = 57.29578f;

	struct Vec { float x = 0, y = 0, z = 0; };

	inline Vec Sub(const Vec& a, const Vec& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

	inline Vec Add(const Vec& a, const Vec& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

	inline Vec Mul(const Vec& a, float s) { return {a.x * s, a.y * s, a.z * s}; }

	inline float Dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

	inline Vec Cross(const Vec& a, const Vec& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

	inline float Length(const Vec& a) { return sqrtf(Dot(a, a)); }

	//published pose of a hull: world = rotate * local + translate, rotate rows are cr[i]
	struct Pose {
		float m[3][3];
		Vec origin;

		Vec Point(const Vec& local) const
		{
			return {origin.x + m[0][0] * local.x + m[0][1] * local.y + m[0][2] * local.z,
				origin.y + m[1][0] * local.x + m[1][1] * local.y + m[1][2] * local.z,
				origin.z + m[2][0] * local.x + m[2][1] * local.y + m[2][2] * local.z};
		}

		Vec Axis(int column) const { return {m[0][column], m[1][column], m[2][column]}; }

		Vec ToLocal(const Vec& world) const
		{
			return {m[0][0] * world.x + m[1][0] * world.y + m[2][0] * world.z,
				m[0][1] * world.x + m[1][1] * world.y + m[2][1] * world.z,
				m[0][2] * world.x + m[1][2] * world.y + m[2][2] * world.z};
		}
	};

	struct Body {
		TESObjectREFR* ref = nullptr;
		hkpRigidBody* body = nullptr;
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		Config* profile = nullptr;
		Pose pose;
		float mass = 0;
		Vec velocity; //game units per second
		Vec angular; //radians per second, world
		bool dynamic = false;
		bool mount = false; //a living mount, kinematic to the joint
	};

	//a living mount has no body to read, its hitch velocity is the actor's motion over the frame
	struct MountTrack {
		UInt32 refID = 0;
		Vec origin;
		float heading = 0;
		Vec velocity;
		float yawRate = 0;
		bool valid = false;
		bool fresh = false;
	};

	//what the joint keeps between frames for one pair
	struct Coupling {
		float fold = 0; //stand, 0 down, 1 folded
		bool standUp = false;
		float breakTime = 0;
		float telemetry = 0;
		Vec visualGap; //world offset from the physics coupler to the drawn ball
		bool visualGapValid = false;
		float visualYaw = 0; //radians the drawn trailer turns to stay inside its yaw travel
		float spin = 0;
	};

	//the pose of a living mount: the actor's position and heading, forward along the heading, left and up completing
	//the right-handed hull frame
	inline Pose MountPose(float x, float y, float z, float heading)
	{
		float sh = sinf(heading), ch = cosf(heading);
		Pose p;
		p.m[0][0] = sh;
		p.m[1][0] = ch;
		p.m[2][0] = 0;
		p.m[0][1] = -ch;
		p.m[1][1] = sh;
		p.m[2][1] = 0;
		p.m[0][2] = 0;
		p.m[1][2] = 0;
		p.m[2][2] = 1;
		p.origin = {x, y, z};
		return p;
	}

	//the pose of a trailer standing on its datum at a heading and a nose-up pitch, as a hull seated on a slope takes it
	inline Pose TrailerPose(const Vec& origin, float heading, float pitch)
	{
		float s = sinf(heading), c = cosf(heading), sp = sinf(pitch), cp = cosf(pitch);
		Vec forward = {s * cp, c * cp, sp}, up = {-s * sp, -c * sp, cp}, left = Cross(up, forward);
		Pose p;
		p.m[0][0] = forward.x;
		p.m[1][0] = forward.y;
		p.m[2][0] = forward.z;
		p.m[0][1] = left.x;
		p.m[1][1] = left.y;
		p.m[2][1] = left.z;
		p.m[0][2] = up.x;
		p.m[1][2] = up.y;
		p.m[2][2] = up.z;
		p.origin = origin;
		return p;
	}

	enum class LayRefusal : UInt8 {
		None,
		Upright, //the tug stands on its nose or tail, no level heading to lay along
		Coupler, //the trailer's coupler sits on its datum
		Ground, //no ground under the datum's place
		Lift, //the hitch is further above or below the datum than the coupler reaches
		Steep //the pitch that meets the hitch is steeper than a seated hull takes
	};

	//what a layout read, for the log when it refuses
	struct LayTrace {
		LayRefusal refusal = LayRefusal::None;
		float flat = 0; //the tug's forward axis across the level
		Vec hitch;
		float probeZ = 0; //the height datumZ is asked from, the hitch's
		float lift = 0, pitch = 0;
		int step = 0;
	};

	//where a trailer stands with its coupler on the tug's hitch and its axis in line with the tug's: its datum on the
	//ground behind, the heading it faces and the pitch about its axle that lifts or lowers its coupler to the hitch.
	//datumZ(x, y, fromZ, z) gives the datum's rest height under a point, asked from the hitch's height, false where
	//there is no ground. false with the refusal in the trace for a tug on its nose or tail, no ground, or a hitch the
	//coupler cannot reach at a pitch a seated hull takes
	template<class DatumZ>
	inline bool LayBehind(const Pose& tug, const Vec& hitchLocal, const Vec& couplerLocal, float steepest, DatumZ datumZ, Vec& origin,
		float& heading, float& pitch, LayTrace* trace = nullptr)
	{
		LayTrace local;
		LayTrace& t = trace ? *trace : local;
		t = LayTrace();
		Vec hitch = tug.Point(hitchLocal), forward = tug.Axis(0);
		t.hitch = hitch;
		t.probeZ = hitch.z;
		float flat = sqrtf(forward.x * forward.x + forward.y * forward.y);
		t.flat = flat;
		if (!(flat > 1e-3f)) {
			t.refusal = LayRefusal::Upright;
			return false;
		}
		forward = {forward.x / flat, forward.y / flat, 0};
		heading = atan2f(forward.x, forward.y);
		pitch = 0;
		float reach = sqrtf(couplerLocal.x * couplerLocal.x + couplerLocal.z * couplerLocal.z), rest = atan2f(couplerLocal.z, couplerLocal.x);
		if (!(reach > 1.0f)) {
			t.refusal = LayRefusal::Coupler;
			return false;
		}
		for (int i = 0; i < 9; i++) {
			t.step = i;
			float along = couplerLocal.x * cosf(pitch) - couplerLocal.z * sinf(pitch);
			origin = {hitch.x - forward.x * along, hitch.y - forward.y * along, 0};
			if (!datumZ(origin.x, origin.y, hitch.z, origin.z)) {
				t.refusal = LayRefusal::Ground;
				return false;
			}
			if (i == 8) return true;
			float lift = (hitch.z - origin.z) / reach;
			t.lift = lift;
			if (lift > 1 || lift < -1) {
				t.refusal = LayRefusal::Lift;
				return false;
			}
			pitch = asinf(lift) - rest;
			t.pitch = pitch;
			if (!(fabsf(pitch) <= steepest)) {
				t.refusal = LayRefusal::Steep;
				return false;
			}
		}
		return true;
	}

	inline const char* Name(LayRefusal refusal)
	{
		switch (refusal) {
			case LayRefusal::Upright: return "the tug stands on its nose or tail";
			case LayRefusal::Coupler: return "the trailer's coupler sits on its datum";
			case LayRefusal::Ground: return "no ground found under the trailer's place";
			case LayRefusal::Lift: return "the hitch is out of the coupler's reach above or below the ground";
			case LayRefusal::Steep: return "the ground behind is steeper than a trailer stands on";
			default: return "laid";
		}
	}

	//the level and the height between the tug's hitch and the trailer's coupler
	inline void HitchGap(const Pose& tug, const Vec& hitchLocal, const Pose& trailer, const Vec& couplerLocal, float& level, float& height)
	{
		Vec gap = Sub(tug.Point(hitchLocal), trailer.Point(couplerLocal));
		level = sqrtf(gap.x * gap.x + gap.y * gap.y);
		height = gap.z;
	}

	enum class Outcome {
		Held,
		Snapped,
		Jackknifed
	};

	void TrackMount(MountTrack& track, TESObjectREFR* ref, float dt);
	//visual = the pose of RotControl, which the chassis presentation tilts and lifts and the ball hitch is drawn on
	bool Resolve(UInt32 refID, Body& out, bool visual = false);
	//a tug is a hull read at its drawn frame or a living mount read from its actor
	bool ResolveTug(UInt32 refID, Body& out, const MountTrack& track);
	Vec CouplerLocal(const Config& c);
	Vec CentreLocal(const Config& c);
	Vec HitchLocal(const Config& c);
	Vec PointVelocity(const Body& b, const Vec& point, const Vec& centreLocal);
	void PointImpulse(const Body& b, const Vec& rWorld, const Vec& impulseGu, bool lever);
	float Yaw(const Vec& from, const Vec& to);
	NiAVObject* Child(NiAVObject* root, const char* name);
	void LogBody(const char* tag, const Body& b);
	void PlayClunk(const Body& trailer);
	Outcome UpdateJoint(Coupling& joint, Body& tug, Body& trailer, float dt, bool driving, float brake);
	void PinVisual(const Body& trailer, const Vec& gapWorld, bool valid, float yaw);
	void RestOnTips(Body& body, float dt);
	void PresentWheels(Body& trailer, float dt, float& spin);
	void PresentStand(NiAVObject* root, float fold);
	void AnimateStand(float& fold, bool up, float dt, UInt32 refID);
	//gross pounds a draught animal draws, the hull and whatever is stored in it, 0 for a hull tug
	float DrawnWeight(const Body& tug, const Body& trailer);
	//parking brake: a free trailer sheds its horizontal velocity within the grip the axle allows
	void ParkingBrake(Body& body, float dt);
}
