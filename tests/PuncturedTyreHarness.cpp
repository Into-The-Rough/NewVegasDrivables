#include "../dynamics/TyreDeformation.h"
#include <cstdio>
#include <cstring>
#include <limits>
#include <cstdint>

namespace Fixture
{
	using UInt8 = unsigned char;
	using UInt32 = unsigned;
	struct NiVector3 { float x, y, z; };
	struct NiMatrix33 { float cr[3][3] = {{1,0,0},{0,1,0},{0,0,1}}; };
	struct Transform { NiVector3 translate = {0,0,0}; float scale = 1; };
	struct NiFixedString
	{
		const char* value;
		static NiFixedString Intern(const char* name) { return { name }; }
	};
	struct NiNode;
	struct NiAVObject
	{
		const char* name = "";
		NiNode* m_parent = nullptr;
		Transform m_transformLocal, m_transformWorld;
		NiMatrix33 rotation;
		unsigned publishes = 0;
		virtual ~NiAVObject() = default;
		virtual NiNode* GetNiNode() { return nullptr; }
		virtual NiAVObject* GetObjectByName(NiFixedString* key)
		{
			return !std::strcmp(name, key->value) ? this : nullptr;
		}
		NiVector3& LocalTranslate() { return m_transformLocal.translate; }
		NiMatrix33& WorldRotate() { return rotation; }
	};
	struct NiNode : NiAVObject
	{
		NiAVObject* children[20] = {};
		unsigned count = 0;
		NiNode* GetNiNode() override { return this; }
		NiAVObject* GetObjectByName(NiFixedString* key) override
		{
			if (auto self = NiAVObject::GetObjectByName(key)) return self;
			for (unsigned i = 0; i < count; i++)
				if (children[i])
					if (auto found = children[i]->GetObjectByName(key)) return found;
			return nullptr;
		}
		void Add(NiAVObject& child) { children[count++] = &child; child.m_parent = this; }
	};
	void UpdateSceneObject(UInt8* object) { reinterpret_cast<NiAVObject*>(object)->publishes++; }

	//the implementation is extracted verbatim; scene lookup/publication are test endpoints
#include <PuncturedTyreImplementation.inc>
	namespace Drivables
	{
		static UInt8* LookupNode(UInt8* root, const char* name)
		{
			auto key = NiFixedString::Intern(name);
			return (UInt8*)((NiAVObject*)root)->GetObjectByName(&key);
		}
		static uintptr_t kAddr_GetObjectByName = (uintptr_t)&LookupNode;
		static void Log(const char*, ...) {}
#define __cdecl
		namespace MountSuspension
		{
			struct NodeRest { UInt8* node; float z; const char* name; };
			struct State { NodeRest nodeRest[24]; UInt32 nodeRestCount = 0; UInt8* nodeRestRoot = nullptr; };
#include <MountSuspensionRestoreImplementation.inc>
		}
		struct Bank { MountSuspension::State mountSuspension; };
		static Bank s_bank;
		static Bank* s_cur = &s_bank;
#include <PuncturedTyreRestoreImplementation.inc>
#undef __cdecl
	}

	struct Vehicle
	{
		NiNode root, wheel, rig, rest, state, wheelRest, bones[16];
		NiAVObject metal;
		char names[16][32];
		Vehicle(bool generic = false)
		{
			root.name = "truck"; wheel.name = "WheelFL"; rig.name = "DrvTyreFLv1";
			rest.name = "DrvTyreFLRest"; metal.name = "WheelFL_Chassis";
			state.name = "DrvTyreFLState"; wheelRest.name = "DrvWheelRest";
			if (generic) {
				rig.name = "DrvTyrev1";
				rest.name = "DrvTyreRest";
				state.name = "DrvTyreState";
			}
			rest.LocalTranslate() = { 46.1624f, 24.3643f, 18.1784f };
			root.Add(wheel); wheel.Add(rig); wheel.Add(metal); rig.Add(rest);
			if (!generic) wheel.Add(wheelRest);
			rig.Add(state);
			for (int i = 0; i < 16; i++) {
				std::snprintf(names[i], sizeof(names[i]), generic ? "DrvTyre%02d" : "DrvTyreFL%02d", i);
				bones[i].name = names[i];
				auto pose = TyreDeformation::Segment(i, rest.LocalTranslate().x,
					rest.LocalTranslate().y, 0, 1, 0, 1);
				bones[i].LocalTranslate() = { pose.x, 0, pose.z };
				rig.Add(bones[i]);
			}
		}
	};
}

static int failures = 0;
static void Check(bool pass, const char* name)
{
	std::printf("%s %s\n", pass ? "PASS" : "FAIL", name);
	if (!pass) failures++;
}

int main()
{
	using namespace Fixture;
	namespace P = Fixture::Drivables::PuncturedTyre;
	Vehicle a, b;
	Check(P::FindOnVehicle(&a.root, 0) == &a.rig && P::Find(&a.wheel) == &a.rig,
		"lookup binds to the requested vehicle and wheel");
	Check(!P::Find(nullptr) && !P::Find(&a.metal) && !P::FindOnVehicle(nullptr, 0),
		"missing scene roots and non-node geometry fail safely");
	Check(P::Apply(&a.rig, 0, 1, {0,0,1}) && a.rig.publishes == 0,
		"healthy tyre skips deformation publication");
	Check(P::Apply(&a.rig, 1, 1, {0,0,1}) && a.rig.publishes == 1,
		"puncture publishes one completed bone pose");
	Check(b.rig.publishes == 0 && b.bones[12].m_transformLocal.scale == 1,
		"another truck with identical bone names is untouched");
	Check(a.metal.m_transformLocal.scale == 1 && a.wheel.m_transformLocal.scale == 1,
		"deformation never scales the metal rim or wheel parent");
	float radius = a.rest.LocalTranslate().x;
	float drop = P::Drop(&a.rig, 1);
	float neutral = -100;
	a.wheel.LocalTranslate().z = -drop;
	Check(P::WheelRest(&a.wheel, neutral) && neutral == 0,
		"punctured live height cannot replace the authored neutral datum");
	Check(std::fabs(a.wheel.LocalTranslate().z + P::CurrentDrop(&a.wheel)) < 0.001f,
		"same-scene reload recovers parked neutral height without the cleared cache");
	float parkedTravel = 5;
	bool stable = true;
	for (int cycle = 0; cycle < 100; cycle++) {
		a.wheel.LocalTranslate().z = parkedTravel - drop;
		P::Apply(&a.rig, 1, 1, {0,0,1});
		float parkedNeutral = a.wheel.LocalTranslate().z + P::CurrentDrop(&a.wheel);
		a.wheel.LocalTranslate().z = parkedNeutral;
		P::Apply(&a.rig, 0, 1, {0,0,1});
		stable &= std::fabs(a.wheel.LocalTranslate().z - parkedTravel) < 0.001f
			&& P::CurrentDrop(&a.wheel) == 0;
	}
	Check(stable, "one hundred puncture-repair cycles preserve suspension travel without drift");
	Check(P::SupportRadius(&a.wheel, radius, 1) == radius,
		"clearance follows the rendered repaired tyre, not a requested puncture");
	P::Apply(&a.rig, 1, 1, {0,0,1});
	Check(std::fabs(P::SupportRadius(&a.wheel, radius, 1) - (radius-drop)) < 0.001f,
		"loaded rendered rubber uses the collapsed support height");
	P::Apply(&a.rig, 1, .5f, {0,0,1});
	Check(P::SupportRadius(&a.wheel, radius, 1) > radius-drop+3,
		"partially relaxed rubber cannot use the fully collapsed clearance radius");
	a.wheel.m_transformWorld.translate = {0, 0, radius - drop};
	Check(std::fabs(P::Contact(&a.rig, 1, {0,0,0}, {0,0,1}) - 1) < 0.001f,
		"a tyre against the ground requests the loaded contact patch");
	a.wheel.m_transformWorld.translate.z += 20;
	Check(P::Contact(&a.rig, 1, {0,0,0}, {0,0,1}) == 0,
		"ground detected below a dangling wheel does not flatten it");
	a.wheel.m_transformWorld.translate = {0.6f * (radius-drop), 0, 0.8f * (radius-drop)};
	Check(std::fabs(P::Contact(&a.rig, 1, {0,0,0}, {0.6f,0,0.8f}) - 1) < 0.001f,
		"contact distance follows the sloping plane, not vertical height");
	a.wheel.m_transformWorld.scale = 2;
	a.wheel.m_transformWorld.translate = {0, 0, 2 * (radius-drop)};
	Check(std::fabs(P::Contact(&a.rig, 1, {0,0,0}, {0,0,1}) - 1) < 0.001f,
		"contact distance respects world scale without changing the wheel");
	a.wheel.m_transformWorld.scale = 1;
	Check(P::Contact(&a.rig, 1, {0,0,0}, {0,0,0}) == 0,
		"missing ground normal releases contact instead of assuming level ground");
	P::Apply(&a.rig, 1, 1, {0,0,1});
	P::Blend(&a.rig, 1, 0, {0,0,1}, 1.0f/60);
	Check(a.state.LocalTranslate().y > 0 && a.state.LocalTranslate().y < 1,
		"contact releases progressively instead of switching poses in one frame");
	for (int i = 0; i < 60; i++) P::Blend(&a.rig, 1, 0, {0,0,1}, 1.0f/60);
	Check(a.state.LocalTranslate().y == 0 && std::fabs(P::CurrentDrop(&a.wheel) - drop) < 0.001f
		&& a.wheel.LocalTranslate().z == parkedTravel && a.wheelRest.LocalTranslate().z == 0,
		"relaxed rubber leaves puncture drop, axle height and authored rest unchanged");
	a.wheel.rotation.cr[0][0] = 0; a.wheel.rotation.cr[0][2] = 1;
	a.wheel.rotation.cr[2][0] = -1; a.wheel.rotation.cr[2][2] = 0;
	P::Apply(&a.rig, 1, 1, {0,0,1});
	bool below = true;
	for (auto& bone : a.bones) below &= -bone.LocalTranslate().x >= -(radius-drop) - 0.001f;
	Check(below, "world-to-wheel normal keeps a quarter-turned contact patch underneath");
	P::Apply(&a.rig, 1, 0, {0,0,1});
	Check(a.bones[0].m_transformLocal.scale == a.bones[8].m_transformLocal.scale,
		"airborne pose releases the loaded sidewall bulge");
	P::Apply(&a.rig, 0, 1, {0,0,1});
	bool repair = true;
	for (int i = 0; i < 16; i++)
		repair &= a.bones[i].m_transformLocal.scale == 1
			&& a.bones[i].LocalTranslate().x == b.bones[i].LocalTranslate().x
			&& a.bones[i].LocalTranslate().z == b.bones[i].LocalTranslate().z;
	Check(repair, "repair returns every bone to the original bind pose");
	unsigned published = a.rig.publishes;
	a.bones[15].name = "missing";
	Check(!P::Apply(&a.rig, 1, 1, {0,0,1}) && a.rig.publishes == published
		&& a.bones[0].m_transformLocal.scale == 1,
		"missing bone rejects the whole pose before any scene mutation");
	a.rest.LocalTranslate().x = std::numeric_limits<float>::quiet_NaN();
	Check(!P::Find(&a.wheel), "invalid rig dimensions are not used for clearance or deflation");
	Vehicle fleet[6] = { true, true, true, true, true, true };
	const char* wheels[6] = { "WheelFL", "WheelFR", "WheelRL", "WheelRR", "WheelR2L", "WheelR2R" };
	bool separate = true;
	for (int w = 0; w < 6; w++) {
		fleet[w].wheel.name = wheels[w];
		if (w) fleet[0].root.Add(fleet[w].wheel);
	}
	for (int w = 0; w < 6; w++) {
		separate &= P::FindOnVehicle(&fleet[0].root, w) == &fleet[w].rig;
		separate &= P::Apply(&fleet[w].rig, 1, 1, {0,0,1});
		for (int other = 0; other < 6; other++)
			separate &= (fleet[other].state.LocalTranslate().x > 0) == (other <= w);
	}
	Check(separate, "six generic tyres sharing bone names deform only their own wheel");
	Check(!P::FindTruckRig(&fleet[0].root) && P::FindTruckRig(&b.root) == &b.rig,
		"fleet rigs cannot opt cars into the legacy truck parking and Base corrections");
	Check(!P::WheelRest(&fleet[0].wheel, neutral), "new cars do not acquire a truck rest datum");
	Check(!P::FindOnVehicle(&fleet[0].root, -1) && !P::FindOnVehicle(&fleet[0].root, 6),
		"invalid wheel indices cannot escape the fixed wheel table");
	P::Apply(&fleet[3].rig, 0, 0, {0,0,1});
	Check(fleet[3].state.LocalTranslate().x == 0 && fleet[2].state.LocalTranslate().x == 1
		&& fleet[4].state.LocalTranslate().x == 1,
		"repairing one generic tyre leaves the other flats unchanged");
	Drivables::s_cur->mountSuspension.nodeRestRoot = (UInt8*)&fleet[0].root;
	Drivables::s_cur->mountSuspension.nodeRestCount = 6;
	for (int w = 0; w < 6; w++)
		Drivables::s_cur->mountSuspension.nodeRest[w] = { (UInt8*)&fleet[w].wheel, 70, wheels[w] };
	bool handoff = true;
	for (int cycle = 0; cycle < 100; cycle++) {
		Drivables::RestoreNodeRest((UInt8*)&fleet[0].root);
		for (int w = 0; w < 6; w++) {
			float neutralZ = fleet[w].wheel.LocalTranslate().z + P::CurrentDrop(&fleet[w].wheel);
			handoff &= std::fabs(neutralZ - 70) < 0.001f;
		}
	}
	Check(handoff, "one hundred rest handoffs preserve each flat's drop and the existing neutral datum");
	return failures ? 1 : 0;
}
