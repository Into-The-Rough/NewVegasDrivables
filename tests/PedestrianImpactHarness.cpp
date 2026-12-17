#define PEDESTRIAN_IMPACT_TEST
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <xmmintrin.h>

using UInt8 = unsigned char;
using UInt32 = unsigned;
struct alignas(16) hkVector4 {
	float x = 0, y = 0, z = 0, w = 0;
	hkVector4() = default;
	hkVector4(float a, float b, float c, float d) : x(a), y(b), z(c), w(d) {}
	explicit hkVector4(__m128 v) { SetPS(v); }
	void SetPS(__m128 v) { _mm_store_ps(&x, v); }
	__m128 PS() const { return _mm_load_ps(&x); }
};
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct hkpWorld {};
struct hkpWorldObject { enum { kFilterFlag_NoCollision = 0x40 }; };
struct Rotation {
	__m128 MultiplyVector(__m128 v) const { return v; }
};
struct hkpMotion {
	enum { kMotionType_FixedRigid = 5, kMotionType_KeyframedRigid = 4 };
	struct { struct { Rotation rotation; } transform; } motionState;
	unsigned type = 2;
	float bodyMassInv = 0.1f;
	hkVector4 linVelocity, angVelocity;
};
struct hkpRigidBody { unsigned collisionType = 1, layerType = 29, filterFlags = 0; hkpWorld* pWorld = nullptr; hkpMotion motion; hkVector4 position; };
struct Collision;
struct NiAVObject { Collision* m_collisionObject = nullptr; virtual ~NiAVObject() = default; };
struct NiNode : NiAVObject { std::map<std::string, hkpRigidBody*> bones; };
struct Collision { struct Wrapper { hkpRigidBody* refObject = nullptr; }* worldObj = nullptr; };
struct BoneNode : NiAVObject {};
struct TESForm {
	unsigned refID = 0, typeID = 0;
	bool actor = false;
	bool IsActor() const { return actor; }
};
struct TESObjectREFR : TESForm {
	TESForm* baseForm = nullptr;
	NiNode* root = nullptr;
	bool deleted = false, disabled = false;
	void* parentCell = this;
	NiVector3 position;
	bool IsDeleted() const { return deleted; }
	bool GetDisabled() const { return disabled; }
	NiNode* GetRefNiNode() { return root; }
};
struct Process { int state = 2; int GetKnockedState() { return state; } };
struct MiddleHighProcess { enum { kState_Ragdolled = 2 }; };
struct Actor : TESObjectREFR {
	bool dead = false;
	Process* baseProcess = nullptr;
	bool GetDead() const { return dead; }
};
struct PlayerCharacter { static Actor* GetSingleton() { return nullptr; } };
constexpr unsigned kFormType_TESObjectREFR = 1;
struct bhkSerializable { hkpRigidBody* body = nullptr; hkVector4 target; };
namespace RagdollSpring {
	static unsigned created = 0, released = 0, moved = 0, impulses = 0;
	static bool writable = true;
	static hkVector4 lastImpulse;
	static hkpRigidBody* impulseBody = nullptr;
	static void (*onImpulse)() = nullptr;
	static bhkSerializable* current = nullptr;
	static void (*onCreate)() = nullptr;
	void ToLocal(hkVector4& out, const hkpRigidBody* b, const hkVector4& p) { out.SetPS(p.PS() - b->position.PS()); }
	void ToWorld(hkVector4& out, const hkpRigidBody* b, const hkVector4& p) { out.SetPS(p.PS() + b->position.PS()); }
	void PointVelocity(hkVector4& out, const hkpRigidBody* b, const hkVector4& p) {
		hkVector4 r(p.PS() - b->position.PS());
		const auto& w = b->motion.angVelocity;
		out = {b->motion.linVelocity.x + w.y*r.z - w.z*r.y,
			b->motion.linVelocity.y + w.z*r.x - w.x*r.z,
			b->motion.linVelocity.z + w.x*r.y - w.y*r.x, 0};
	}
	bool ApplyImpulse(hkpRigidBody* body, const hkVector4& impulse) {
		if (!writable) return false;
		++impulses; lastImpulse = impulse; impulseBody = body;
		body->motion.linVelocity.SetPS(body->motion.linVelocity.PS() + impulse.PS() * _mm_set1_ps(body->motion.bodyMassInv));
		if (onImpulse) onImpulse();
		return true;
	}
	hkpRigidBody* Body(bhkSerializable* s) { return s->body; }
	void Release(bhkSerializable* s) { if (s) { ++released; delete s; current = nullptr; } }
	bhkSerializable* Create(hkpRigidBody* b, const hkVector4&, const hkVector4& target, float accel) {
		assert(b->pWorld && std::isfinite(accel) && accel > 0);
		++created; auto result = current = new bhkSerializable{b, target};
		if (onCreate) onCreate();
		return result;
	}
	void Move(bhkSerializable* s, const hkVector4& target) { ++moved; s->target = target; }
}
namespace ContactFilter { constexpr unsigned kLayerDeadBiped = 29; }
namespace Drivables {
	struct Config { bool runOverInteraction = true, oneBody = true, havokDrive = true, nodeWheels = true, hopper = false, hoverRigidFlight = false, exposed = false; float runOverMinSpeed = 210; };
	Config s_cfg;
	bool s_driving = true;
	struct Frame {
		struct { float speed = 700; } planarMotion;
	} frame;
	Frame* s_cur = &frame;
	float s_fAlpha = 0;
	float s_hkImpScale = 2;
	unsigned s_hkProxyID = 10;
	constexpr unsigned kAddr_GetObjectByName = 0x4AAE30;
	constexpr float kHavokPerGameVel = 0.0699219f, kGameUnitsPerHavok = 7;
	struct Session {
		bool driving = true;
		Config cfg;
		struct { float speed = 700; } planarMotion;
	} session;
	namespace HungParts {
		bool spikes = false;
		bool Spiked(unsigned, bool) { return spikes; }
	}
	namespace RideImpact {
		bool ally = false;
		bool Protected(Actor*, unsigned, bool playerSide) { return playerSide && ally; }
	}
	static bool passenger = false;
	static bool hoodPresent = false;
	std::map<unsigned, UInt8> s_hoodStateMap;
	UInt8 VehicleHoodState(unsigned id) { return s_hoodStateMap[id]; }
	unsigned BuiltinVehicleLow(unsigned form) { return (form >> 24) <= 1 ? form & 0xFFFFFF : 0; }
	static TESObjectREFR hullRef;
	static Actor victim;
	static hkpRigidBody hullBody;
	static std::map<unsigned, TESForm*> forms;
	bool HasExposedRider(const Config& c) { return c.exposed; }
	UInt8* FindHoodBone(TESObjectREFR* ref) { return hoodPresent ? (UInt8*)ref->root : nullptr; }
	namespace OneBody { unsigned ProfileFormForRef(TESObjectREFR* ref) { return ref->baseForm->refID; } }
	bool HkActive() { return true; }
	bool IsRegisteredVehicleActor(TESObjectREFR*) { return false; }
	bool IsCombatSurrogate(unsigned) { return false; }
	namespace SeatOccupancy { bool IsSeatedOccupant(unsigned) { return passenger; } }
	unsigned RideVehicleForDriver(unsigned) { return 0; }
	Session* SessionForVehicle(unsigned id) { return id == hullRef.refID ? &session : nullptr; }
	float EffectiveDynamicsHalfTrack(const Config&, float) { return 70; }
	TESForm* LookupForm(unsigned id) { auto it = forms.find(id); return it == forms.end() ? nullptr : it->second; }
	UInt8* HkResolveBody(TESObjectREFR* ref, UInt8** wrapper, NiAVObject** root) {
		assert(ref == &hullRef); *wrapper = nullptr; *root = ref->root; return (UInt8*)&hullBody;
	}
	std::string lastLog;
	void Log(const char* format, ...) {
		char buffer[512];
		va_list args; va_start(args, format);
		vsnprintf(buffer, sizeof(buffer), format, args); va_end(args);
		lastLog = buffer;
	}
}
static unsigned randomSample = 9999;
unsigned GetRandomUInt(unsigned bound) { return randomSample % bound; }
template<class T> T CdeclCall(unsigned address, NiNode* root, const char* name) {
	assert(address == 0x4AAE30);
	static Collision::Wrapper wrapper;
	static Collision collision{&wrapper};
	static BoneNode node;
	node.m_collisionObject = &collision;
	auto it = root->bones.find(name);
	if (it == root->bones.end()) return nullptr;
	wrapper.refObject = it->second;
	return (T)&node;
}

#include "drivables/PedestrianImpact.cpp"

int main()
{
	using namespace Drivables;
	using namespace Drivables::PedestrianImpact;
	hkpWorld world;
	NiNode hullRoot, actorRoot;
	TESForm hullBase, actorBase;
	hullBase.refID = 100; actorBase.refID = 200;
	hullRef.refID = 10; hullRef.typeID = kFormType_TESObjectREFR; hullRef.baseForm = &hullBase; hullRef.root = &hullRoot;
	victim.refID = 20; victim.actor = true; victim.baseForm = &actorBase; victim.root = &actorRoot;
	Process process; victim.baseProcess = &process;
	hullBody.pWorld = &world; hullBody.layerType = 35;
	auto speed = [](float gameUnits) { hullBody.motion.linVelocity.x = gameUnits * kHavokPerGameVel * s_hkImpScale; };
	speed(700);
	hkpRigidBody torso, calf;
	torso.pWorld = calf.pWorld = &world;
	actorRoot.bones["Bip01 Spine2"] = &torso;
	actorRoot.bones["Bip01 L Calf"] = &calf;
	forms[10] = &hullRef; forms[20] = &victim;
	alignas(16) float point[4] = {1, 2, 3, 0};
	auto begin = [&] { unsigned ticket = Prepare(&hullRef, &victim); assert(ticket); Arm(ticket); return ticket; };
	auto hit = [&](hkpRigidBody& body, const float* p) { begin(); Capture(&hullBody, &body, p); Update(0.016f); };
	HungParts::spikes = RideImpact::ally = true;
	hit(torso, point);
	assert(!RagdollSpring::current && lastLog.find("protected") != std::string::npos);
	HungParts::spikes = RideImpact::ally = false;
	begin(); Update(0.016f);
	assert(!RagdollSpring::current && !RagdollSpring::impulses);
	Capture(&hullBody, &torso, point); Update(0.016f);
	assert(!RagdollSpring::current && !RagdollSpring::impulses);
	assert(lastLog.find("free contact Bip01 Spine2") != std::string::npos);
	assert(!Prepare(&hullRef, &victim));
	Update(0.3f); Update(0.7f); Update(1.0f);
	assert(lastLog.find("observation-ended") != std::string::npos);
	assert(RagdollSpring::moved == 0);

	hit(calf, point);
	assert(RagdollSpring::current && RagdollSpring::current->body == &calf);
	unsigned moves = RagdollSpring::moved;
	speed(0); hullBody.motion.angVelocity.z = 12;
	Update(0.1f);
	assert(RagdollSpring::current && RagdollSpring::moved == moves + 1);
	//braking/turning alone are not release events; strain in the attachment is
	calf.position.x = 6;
	Update(0.016f);
	assert(!RagdollSpring::current && lastLog.find("snag-stretched") != std::string::npos);
	calf.position = {}; hullBody.motion.angVelocity = {}; speed(700);
	hit(calf, point); process.state = 6; Update(0.016f);
	assert(!RagdollSpring::current);
	process.state = 2;
	hit(calf, point); RagdollSpring::current->body = nullptr; Update(0.016f);
	assert(!RagdollSpring::current && lastLog.find("body-removed") != std::string::npos);
	hit(calf, point); Forget(hullRef.refID); assert(!RagdollSpring::current);
	unsigned created = RagdollSpring::created;
	begin(); Capture(&hullBody, &calf, point); Reset(); Update(0.016f);
	assert(RagdollSpring::created == created);
	unsigned ticket = begin(); forms.erase(victim.refID); Arm(ticket);
	Capture(&hullBody, &calf, point); Update(0.016f);
	assert(RagdollSpring::created == created); forms[20] = &victim;
	hit(calf, point); passenger = true; Update(0.016f);
	assert(!RagdollSpring::current); passenger = false;
	s_cfg.runOverInteraction = false; assert(!Prepare(&hullRef, &victim)); s_cfg.runOverInteraction = true;
	hit(calf, point); forms.erase(victim.refID); Update(0.016f);
	assert(!RagdollSpring::current); forms[20] = &victim;
	RagdollSpring::onCreate = Reset; hit(calf, point); RagdollSpring::onCreate = nullptr;
	assert(RagdollSpring::created == RagdollSpring::released);
	begin(); Capture(&hullBody, &calf, point); victim.dead = true; Update(0.016f);
	assert(RagdollSpring::current); Reset(); victim.dead = false;
	created = RagdollSpring::created;
	begin(); for (int i = 0; i < 7; ++i) Update(0.1f);
	Capture(&hullBody, &calf, point); Update(0.016f);
	assert(RagdollSpring::created == created);
	hit(calf, point); for (int i = 0; i < 51; ++i) Update(0.1f);
	assert(!RagdollSpring::current && lastLog.find("safety-timeout") != std::string::npos);
	hit(calf, point); calf.filterFlags = hkpWorldObject::kFilterFlag_NoCollision; Update(0.016f);
	assert(!RagdollSpring::current); calf.filterFlags = 0;

	hullBase.refID = Drivables::HighwaymanBonnet::kProfileLow;
	hoodPresent = true;
	torso.position = {180.0f/7, 0, 65.0f/7, 0};
	torso.motion.linVelocity = {};
	alignas(16) float kneeHit[4] = {175.0f/7, 0, 22.0f/7, 0};
	created = RagdollSpring::created;
	hit(calf, kneeHit);
	assert(!RagdollSpring::current && RagdollSpring::impulses == 1);
	assert(RagdollSpring::impulseBody == &torso);
	assert(RagdollSpring::lastImpulse.x == 0 && RagdollSpring::lastImpulse.y == 0 && RagdollSpring::lastImpulse.z > 0);
	assert(lastLog.find("bonnet-assist contact Bip01 L Calf") != std::string::npos);
	auto velocity = torso.motion.linVelocity;
	auto position = torso.position;
	//the engine contract adds impulse / mass once, without position writes or further target updates
	assert(std::fabs(velocity.z - RagdollSpring::lastImpulse.z * torso.motion.bodyMassInv) < 0.0001f);
	moves = RagdollSpring::moved;
	for (int i = 0; i < 250; ++i) Update(0.016f);
	assert(RagdollSpring::impulses == 1 && RagdollSpring::created == created && RagdollSpring::moved == moves);
	assert(torso.motion.linVelocity.z == velocity.z && torso.position.z == position.z && torso.position.x == position.x);

	torso.position.z = 115.0f/7; torso.motion.linVelocity = {};
	hit(calf, kneeHit);
	assert(RagdollSpring::impulses == 1 && !RagdollSpring::current);
	Reset(); torso.position.z = 65.0f/7;
	torso.motion.linVelocity.z = 500 * kHavokPerGameVel * s_hkImpScale;
	hit(calf, kneeHit); assert(RagdollSpring::impulses == 1); Reset();
	torso.motion.linVelocity = hullBody.motion.linVelocity;
	hit(calf, kneeHit); assert(RagdollSpring::impulses == 1); Reset();
	torso.motion.linVelocity = {};
	RagdollSpring::writable = false;
	hit(calf, kneeHit); assert(RagdollSpring::impulses == 1 && !RagdollSpring::current);
	Reset(); RagdollSpring::writable = true;
	RagdollSpring::onImpulse = Reset;
	hit(calf, kneeHit); RagdollSpring::onImpulse = nullptr;
	assert(RagdollSpring::impulses == 2);
	for (const auto& e : s_entries) assert(!e.ticket);

	//equal centre velocities can still close at the impact point through hull rotation
	torso.motion.linVelocity = hullBody.motion.linVelocity;
	hullBody.motion.angVelocity.y = 10;
	hit(calf, kneeHit); assert(RagdollSpring::impulses == 2); Reset();
	//pitch already gives enough relative rise; yaw can close laterally without that rise
	hullBody.motion.angVelocity = {0, 0, 10, 0}; torso.position.y = -20.0f/7;
	hit(calf, kneeHit); assert(RagdollSpring::impulses == 3); Reset();
	hullBody.motion.angVelocity = {}; torso.motion.linVelocity = {}; torso.position.y = 0;
	randomSample = 0;
	hit(calf, kneeHit); float lowImpulse = RagdollSpring::lastImpulse.z; Reset();
	torso.motion.linVelocity = {}; randomSample = 9999;
	hit(calf, kneeHit); assert(RagdollSpring::lastImpulse.z >= lowImpulse); Reset();

	//a new body at the same bone name cannot inherit the observation's identity
	torso.motion.linVelocity = {};
	hit(calf, kneeHit);
	hkpRigidBody replacement = torso;
	actorRoot.bones["Bip01 Spine2"] = &replacement;
	Update(0.3f); assert(lastLog.find("body-changed") != std::string::npos);
	actorRoot.bones["Bip01 Spine2"] = &torso;
	assert(RagdollSpring::created == RagdollSpring::released);
	for (unsigned form : {0x01000B03u, 0x0124BA75u, 0x4224BA75u}) {
		Reset();
		hullBase.refID = form;
		torso.motion.linVelocity = {};
		unsigned before = RagdollSpring::impulses;
		unsigned ticket = begin();
		for (const auto& entry : s_entries)
			if (entry.ticket == ticket) {
				assert(entry.hullBase == form);
				assert(entry.bonnetProfile == (form == 0x4224BA75 ? nullptr : PedestrianBonnet::Find(0xB03)));
			}
		Capture(&hullBody, &calf, kneeHit);
		Update(0.016f);
		assert(RagdollSpring::impulses == before + (form != 0x4224BA75));
	}
	Reset();
	puts("PASS production pedestrian lifecycle, one-shot impulse / mass contract, free handoff, angular point velocity, stretch break and callback reset");
}
