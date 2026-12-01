#include "../dynamics/TruckStance.h"
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>

namespace Fixture
{
	using UInt8 = unsigned char;
	using UInt32 = unsigned;
	struct NiVector3 { float x = 0, y = 0, z = 0; };
	struct Matrix { float cr[3][3] = {{1,0,0},{0,1,0},{0,0,1}}; };
	struct Transform { NiVector3 translate; float scale = 1; };
	struct NiAVObject
	{
		NiAVObject* m_parent = nullptr;
		Transform m_transformLocal, m_transformWorld;
		Matrix rotation;
		float rest = 0, drop = 0, ground = 0;
		bool metadata = true, hit = true;
		NiAVObject* wheels[6] = {};
		NiVector3& LocalTranslate() { return m_transformLocal.translate; }
		Matrix& WorldRotate() { return rotation; }
	};
	struct TESObjectREFR
	{
		UInt32 refID = 7;
		NiVector3 position;
		NiAVObject* root = nullptr;
	};
	struct PlayerCharacter { static PlayerCharacter* GetSingleton() { return nullptr; } };
	static int locationWrites = 0, rootWrites = 0, updates = 0, probes = 0;
	static constexpr int kAddr_SetLocationOnReference = 1, kAddr_NiNodeSetLocalTranslate = 2;
	static UInt8* GetVehicleNode(TESObjectREFR* vehicle) { return (UInt8*)vehicle->root; }
	static UInt32 VehicleFilterInfo(TESObjectREFR*, int layer) { return layer; }
	static const char* kWheelNames6[] = {"FL", "FR", "RL", "RR", "R2L", "R2R"};
	static UInt8* FindWheelNode(UInt8* object, const char* name)
	{
		for (int i = 0; i < 6; i++)
			if (!std::strcmp(name, kWheelNames6[i])) return (UInt8*)((NiAVObject*)object)->wheels[i];
		return nullptr;
	}
	template<class T> T ThisCall(int address, TESObjectREFR* vehicle, NiVector3* position)
	{
		if (address != kAddr_SetLocationOnReference) return 0;
		locationWrites++;
		vehicle->position = *position;
		return 1;
	}
	template<class T> T ThisCall(int address, NiAVObject* root, NiVector3* position)
	{
		if (address == kAddr_NiNodeSetLocalTranslate) {
			rootWrites++;
			root->LocalTranslate() = *position;
		}
	}
	static void UpdateSceneObject(UInt8*) { updates++; }
	static void Log(const char*, ...) {}
	namespace Drivables
	{
		struct Config
		{
			bool oneBody = true, tandemRear = true;
			float wheelRadF = 46, wheelRadR = 46, wheelHalfWidthF = 18, wheelHalfWidthR = 18;
			float wheelTravelUpF = 14, wheelTravelUpR = 7, travelF = 14, travelR = 14;
		};
		static bool UsesWheelWidthGuard(const Config& c) { return c.wheelHalfWidthF > 0 && c.wheelHalfWidthR > 0; }
		static std::map<UInt32, float> s_tyreVisualBase;
		struct WheelClearanceProbe { float clearance = 0; };
		static bool MeasureWheelWidthClearance(NiAVObject* wheel, TESObjectREFR* vehicle,
			PlayerCharacter*, UInt32, float radius, float, WheelClearanceProbe& result)
		{
			probes++;
			result.clearance = vehicle->position.z + 46 + wheel->LocalTranslate().z
				* wheel->m_parent->WorldRotate().cr[2][2] * wheel->m_parent->m_transformWorld.scale
				- radius - wheel->ground;
			return wheel->hit;
		}
		namespace RestingVehicle
		{
			void InvalidateTyreVisual(unsigned id) { s_tyreVisualBase.erase(id); }
		}
		namespace PuncturedTyre
		{
			static NiAVObject* FindTruckRig(NiAVObject* root) { return root->metadata ? root : nullptr; }
			static bool WheelRest(NiAVObject* wheel, float& z) { z = wheel->rest; return wheel->metadata; }
			static float CurrentDrop(NiAVObject* wheel) { return wheel->drop; }
			bool SettleParked(TESObjectREFR* vehicle, const Config& c);
		}
		//production parked stance; only native and cache endpoints above are mocked
#include <TruckStanceImplementation.inc>
	}
	struct Truck
	{
		NiAVObject root, wheels[6];
		TESObjectREFR vehicle;
		Drivables::Config config;
		Truck()
		{
			vehicle.root = &root;
			for (int i = 0; i < 6; i++) { root.wheels[i] = &wheels[i]; wheels[i].m_parent = &root; }
			locationWrites = rootWrites = updates = probes = 0;
			Drivables::s_tyreVisualBase[vehicle.refID] = 123;
		}
		bool Settle() { return Drivables::PuncturedTyre::SettleParked(&vehicle, config); }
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
	Truck flat;
	Check(flat.Settle() && flat.vehicle.position.z == 0 && locationWrites == 1
		&& rootWrites == 1 && updates == 1 && probes == 6, "healthy truck publishes one unchanged pose");
	Check(Drivables::s_tyreVisualBase.empty(), "successful stance invalidates only the derived neutral cache");
	Truck terrain;
	for (int i = 0; i < 6; i++) terrain.wheels[i].ground = (float)i * 2;
	bool ok = terrain.Settle();
	for (int i = 0; i < 6; i++)
		ok &= std::fabs(terrain.vehicle.position.z + terrain.wheels[i].LocalTranslate().z - i * 2) < 0.001f;
	Check(ok, "production adapter seats all six wheels on uneven ground");
	float z = terrain.vehicle.position.z;
	for (int i = 0; i < 100; i++) ok &= terrain.Settle();
	Check(ok && std::fabs(terrain.vehicle.position.z - z) < 0.001f, "100 parked reconfigurations cannot ratchet height");
	Truck punctured;
	punctured.wheels[0].drop = 9.8f;
	punctured.wheels[0].LocalTranslate().z = -9.8f;
	Check(punctured.Settle() && std::fabs(punctured.vehicle.position.z) < 0.001f
		&& std::fabs(punctured.wheels[0].LocalTranslate().z + 9.8f) < 0.001f,
		"puncture drop cancels support-radius loss without moving the truck datum");
	Truck missed;
	missed.wheels[5].hit = false;
	missed.wheels[0].LocalTranslate().z = 3;
	Check(!missed.Settle() && missed.wheels[0].LocalTranslate().z == 3
		&& locationWrites == 0 && rootWrites == 0 && updates == 0
		&& Drivables::s_tyreVisualBase.count(7), "last-wheel query failure makes no partial writes");
	Truck invalid;
	invalid.wheels[5].metadata = false;
	Check(!invalid.Settle() && locationWrites == 0 && updates == 0, "missing authored rest fails closed");
	Truck range;
	range.vehicle.position.x = 4096000;
	Check(!range.Settle() && locationWrites == 0 && updates == 0, "engine reset-position boundary is never published");
	range.vehicle.position.x = std::numeric_limits<float>::quiet_NaN();
	Check(!range.Settle() && locationWrites == 0, "invalid coordinates cannot reach the engine setter");
	Truck other;
	other.root.metadata = false;
	Check(!other.Settle() && probes == 0 && updates == 0, "unmarked fleet vehicles never enter the truck path");
	Check(!Drivables::PuncturedTyre::SettleParked(nullptr, other.config), "null reference is rejected");
	return failures ? 1 : 0;
}
