#include "../dynamics/TyreDeformation.h"
#include <cstdint>
#include <cstdio>
#include <map>

namespace Fixture
{
	using UInt8 = unsigned char;
	using UInt32 = unsigned;
	struct NiVector3 { float x = 0, y = 0, z = 0; };
	struct Transform { NiVector3 translate; };
	struct NiNode
	{
		NiNode* m_parent = nullptr;
		Transform m_transformWorld;
		float flat = 0, contact = 0;
		NiVector3 normal;
		unsigned writes = 0;
	};
	using NiAVObject = NiNode;
	constexpr int kFormType_TESObjectREFR = 1;
	struct TESForm { int typeID = kFormType_TESObjectREFR; };
	struct TESObjectREFR : TESForm
	{
		UInt32 refID = 0;
		bool parentCell = true, hit = true, driving = false, coasting = false;
		NiNode* rig = nullptr;
		NiNode* otherRigs[6] = {};
		NiVector3 ground, normal = {0,0,1}, position;
		unsigned queries = 0;
	};
	struct PlayerCharacter { static PlayerCharacter* GetSingleton() { return nullptr; } };
	struct GroundProbePolicy { bool visualWheelSupport = false; float axleZ = 0; };
	static std::map<UInt32, TESObjectREFR*> forms;
	static std::map<UInt32, UInt8> s_tyreStateMap;
	static unsigned queries = 0;
	static TESForm* LookupForm(UInt32 id) { auto found = forms.find(id); return found == forms.end() ? nullptr : found->second; }
	static bool AnySessionDriving(UInt32 id) { auto found = forms.find(id); return found != forms.end() && found->second->driving; }
	static bool IsUnoccupiedCoasting(UInt32 id) { auto found = forms.find(id); return found != forms.end() && found->second->coasting; }
	static UInt8* GetVehicleNode(TESObjectREFR* vehicle) { return (UInt8*)vehicle; }
	static UInt32 VehicleFilterInfo(TESObjectREFR*, int layer) { return layer; }
	static bool ProbeGroundSelected(float, float, float, UInt32, float* ground,
		void*, void*, TESObjectREFR* vehicle, PlayerCharacter*, void*, void*,
		NiVector3* normal, void*, GroundProbePolicy* policy)
	{
		queries++;
		vehicle->queries++;
		if (!policy->visualWheelSupport || !vehicle->hit) return false;
		*ground = vehicle->ground.z;
		*normal = vehicle->normal;
		return true;
	}
	namespace Drivables
	{
		namespace RestingVehicle
		{
			unsigned TyreMask(unsigned id) { auto found = s_tyreStateMap.find(id); return found == s_tyreStateMap.end() ? 0 : found->second; }
			int QueryContext() { return 0; }
		}
		namespace SceneQueries
		{
			struct GroundRequest { NiVector3 position; UInt32 filterInfo; TESObjectREFR* vehicle; PlayerCharacter* player; GroundProbePolicy* policy; };
			struct GroundOutputs { float* height; void* material; void* base; void* owner; void* body; NiVector3* normal; };
			bool ProbeGroundSelected(int, const GroundRequest& request, const GroundOutputs& output)
			{
				return Fixture::ProbeGroundSelected(request.position.x, request.position.y, request.position.z,
					request.filterInfo, output.height, nullptr, nullptr, request.vehicle, request.player,
					nullptr, nullptr, output.normal, nullptr, request.policy);
			}
		}
		namespace PuncturedTyre
		{
			static NiNode* FindOnVehicle(NiAVObject* root, int wheel)
			{
				auto vehicle = (TESObjectREFR*)root;
				return wheel == 0 ? vehicle->rig : vehicle->otherRigs[wheel];
			}
			static float Contact(NiNode* rig, float flat, const NiVector3& point, const NiVector3& normal)
			{
				const auto& center = rig->m_parent->m_transformWorld.translate;
				float distance = (center.x-point.x)*normal.x + (center.y-point.y)*normal.y
					+ (center.z-point.z)*normal.z;
				return TyreDeformation::Contact(46, 24, flat, distance);
			}
			static bool Apply(NiNode* rig, float flat, float contact, const NiVector3& normal)
			{
				rig->flat = flat;
				rig->contact = contact;
				rig->normal = normal;
				rig->writes++;
				return true;
			}
			static bool Blend(NiNode* rig, float flat, float contact, const NiVector3& normal, float dt)
			{
				return Apply(rig, flat, TyreDeformation::BlendContact(rig->contact, contact, dt), normal);
			}
		}
		//production scheduler, with scene/form/query endpoints substituted above
#include <PuncturedTyreParkedImplementation.inc>
	}
	struct Truck
	{
		NiNode wheel, rig;
		TESObjectREFR vehicle;
		void Register(UInt32 id)
		{
			rig.m_parent = &wheel;
			wheel.m_transformWorld.translate.z = 46 - TyreDeformation::Drop(46, 24, 1);
			vehicle.refID = id;
			vehicle.rig = &rig;
			forms[id] = &vehicle;
			s_tyreStateMap[id] = 1;
		}
		void Queue(float flat = 1) { Drivables::PuncturedTyre::ApplyParked(&vehicle, &rig, flat, 0); }
	};
}

static int failures = 0;
static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}
int main()
{
	using namespace Fixture;
	namespace P = Fixture::Drivables::PuncturedTyre;
	constexpr float dt = 1.0f/60;
	Truck truck;
	truck.Register(1);
	truck.Queue();
	Check(queries == 0 && truck.rig.contact == 0, "queueing deflation does not assume full ground contact");
	P::UpdateParked(dt);
	Check(queries == 1 && truck.rig.contact > 0 && truck.rig.contact < 1,
		"parked contact is probed and eased rather than snapped");
	float axle = truck.wheel.m_transformWorld.translate.z;
	for (int i = 0; i < 60; i++) P::UpdateParked(dt);
	Check(truck.rig.contact > 0.999f && truck.vehicle.position.z == 0
		&& truck.wheel.m_transformWorld.translate.z == axle,
		"rubber settles without changing reference or wheel coordinates");
	truck.wheel.m_transformWorld.translate.z += 30;
	for (int i = 0; i < 60; i++) P::UpdateParked(dt);
	Check(truck.rig.contact == 0 && truck.rig.flat == 1,
		"a dangling parked wheel relaxes while remaining punctured");
	truck.wheel.m_transformWorld.translate.z = axle;
	truck.vehicle.normal = {0.6f, 0, 0.8f};
	for (int i = 0; i < 60; i++) P::UpdateParked(dt);
	Check(truck.rig.normal.x == 0.6f && truck.rig.normal.z == 0.8f,
		"parked deformation receives the actual ground normal");
	truck.vehicle.hit = false;
	for (int i = 0; i < 60; i++) P::UpdateParked(dt);
	Check(truck.rig.contact == 0, "query failure releases the dent instead of inventing support");
	unsigned before = truck.rig.writes;
	truck.vehicle.driving = true;
	P::UpdateParked(dt);
	truck.Queue();
	Check(truck.rig.writes == before, "parked presentation cannot fight the driving owner");
	truck.vehicle.driving = false;
	truck.vehicle.coasting = true;
	truck.Queue();
	P::UpdateParked(dt);
	Check(truck.rig.writes == before, "coasting also retains exclusive presentation ownership");
	truck.vehicle.coasting = false;
	truck.Queue();
	NiNode replacement;
	replacement.m_parent = &truck.wheel;
	truck.vehicle.rig = &replacement;
	before = truck.rig.writes;
	P::UpdateParked(dt);
	Check(truck.rig.writes == before && replacement.writes == 0,
		"a rebuilt scene invalidates the identity token without dereferencing stale nodes");
	truck.vehicle.rig = &truck.rig;
	truck.Queue();
	truck.Queue(0);
	before = truck.rig.writes;
	P::UpdateParked(dt);
	Check(truck.rig.flat == 0 && truck.rig.contact == 0 && truck.rig.writes == before,
		"repair clears the scheduled deformation");
	truck.Queue();
	P::ResetParked();
	before = truck.rig.writes;
	P::UpdateParked(dt);
	Check(truck.rig.writes == before, "world reset drops all parked visual jobs");
	forms.clear(); s_tyreStateMap.clear();
	Truck many[65];
	for (unsigned i = 0; i < 65; i++) { many[i].Register(i+1); many[i].Queue(); }
	bool budget = true;
	for (int i = 0; i < 128; i++) {
		unsigned start = queries;
		P::UpdateParked(dt);
		budget &= queries - start <= 1;
	}
	bool fair = true;
	for (unsigned i = 0; i < 64; i++) fair &= many[i].vehicle.queries > 0;
	Check(budget && fair, "64 punctured tyres share one parked query per frame without starvation");
	Check(many[64].vehicle.queries == 0 && many[64].rig.contact == 0,
		"full tracking capacity degrades to relaxed rubber without unbounded allocation");
	before = many[0].rig.writes;
	P::UpdateParked(0);
	Check(many[0].rig.writes == before, "paused updates leave the visual state untouched");
	P::ResetParked();
	many[0].Queue();
	s_tyreStateMap.clear();
	before = many[0].rig.writes;
	P::UpdateParked(dt);
	Check(many[0].rig.writes == before, "reset damage state cannot be reflattened by an old visual job");
	P::ResetParked();
	forms.clear(); s_tyreStateMap.clear();
	truck.Register(99);
	truck.vehicle.hit = true; truck.vehicle.normal = {0,0,1};
	NiNode wheels[6], rigs[6];
	for (int w = 1; w < 6; w++) {
		rigs[w].m_parent = &wheels[w];
		wheels[w].m_transformWorld.translate.z = axle;
		truck.vehicle.otherRigs[w] = &rigs[w];
		P::ApplyParked(&truck.vehicle, &rigs[w], 1, w);
	}
	truck.Queue(); s_tyreStateMap[99] = 63;
	for (int i = 0; i < 120; i++) P::UpdateParked(dt);
	bool independent = truck.rig.contact > 0.99f;
	for (int w = 1; w < 6; w++) independent &= rigs[w].contact > 0.99f;
	Check(independent, "all six tyres on one parked vehicle retain independent contact jobs");
	P::ApplyParked(&truck.vehicle, &rigs[3], 0, 3);
	s_tyreStateMap[99] &= ~(1 << 3);
	unsigned repairedWrites = rigs[3].writes;
	unsigned flatWrites = rigs[2].writes;
	for (int i = 0; i < 60; i++) P::UpdateParked(dt);
	Check(rigs[3].writes == repairedWrites && rigs[3].flat == 0
		&& rigs[2].writes > flatWrites && rigs[2].flat == 1,
		"repair clears only the matching wheel key and damage bit");
	s_tyreStateMap[99] &= ~1;
	before = truck.rig.writes; flatWrites = rigs[5].writes;
	P::UpdateParked(dt);
	Check(truck.rig.writes == before && rigs[5].writes > flatWrites,
		"a healthy front-left tyre cannot cancel the other punctured wheels");
	flatWrites = rigs[2].writes;
	P::ApplyParked(&truck.vehicle, &rigs[2], 1, -1);
	P::ApplyParked(&truck.vehicle, &rigs[2], 1, 6);
	Check(rigs[2].writes == flatWrites, "invalid wheel indices do not register parked jobs");
	return failures ? 1 : 0;
}
