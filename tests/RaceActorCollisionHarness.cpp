#include <cassert>
#include <cstdio>
#include <thread>
#include <atomic>

struct TESForm { bool vehicle = false; } vehicleBase, actorBase;
class TESObjectREFR {
public:
	unsigned refID = 0;
	TESForm* baseForm = &actorBase;
	bool actor = false;
	bool IsActor() const { return actor; }
};
class Actor : public TESObjectREFR {
public:
	unsigned lifeState = 0;
	bool GetDead() const { return lifeState == 1 || lifeState == 2; }
};
struct hkCdBody {
	const hkCdBody* parent = nullptr;
	TESObjectREFR* owner = nullptr;
	const hkCdBody* GetRoot() const { return parent ? parent->GetRoot() : this; }
	TESObjectREFR* GetParentRef() const { return GetRoot()->owner; }
};
struct hkpCollidableHeader : hkCdBody { unsigned filterInfo = 0; };
constexpr unsigned LAYER_BIPED=8, LAYER_DEADBIP=29, LAYER_CHARCONTROLLER=30;
namespace Drivables {
	bool IsWorkerVehicleBase(TESForm* base) { return base && base->vehicle; }
	void Log(const char*, ...) {}
}
#define RACE_ACTOR_COLLISION_TEST
#include "../drivables/RaceActorCollision.cpp"

int main()
{
	using namespace Drivables::RaceActorCollision;
	Actor npc, creature, horse;
	npc.actor=creature.actor=horse.actor=true;
	npc.refID=10; creature.refID=11; horse.refID=12;
	vehicleBase.vehicle=true; horse.baseForm=&vehicleBase;
	TESObjectREFR car, hull, wall, opponent;
	car.refID=100; hull.refID=101; wall.refID=102; opponent.refID=103;
	hkpCollidableHeader a, b;
	a.owner=&hull; a.filterInfo=35;
	b.owner=&npc;
	hkCdBody childA, childB;
	childA.parent=&a; childB.parent=&b;
	assert(!Ignores(car.refID,&npc));
	Bind(car.refID,hull.refID);
	for (auto* actor : {&npc,&creature}) {
		b.owner=actor;
		for (unsigned layer : {LAYER_BIPED,LAYER_DEADBIP,LAYER_CHARCONTROLLER}) {
			b.filterInfo=layer;
			for (unsigned state : {0u,1u,2u,3u,5u}) {
				actor->lifeState=state;
				bool alive=state!=1 && state!=2;
				assert(Ignores(car.refID,actor)==alive);
				assert(IgnorePair(&childA,&childB)==alive);
				assert(IgnorePair(&childB,&childA)==alive);
			}
		}
	}
	npc.lifeState=0;
	for (auto* other : {&wall,&opponent,static_cast<TESObjectREFR*>(&horse)}) {
		b.owner=other;
		assert(!Ignores(car.refID,other));
		assert(!IgnorePair(&a,&b));
	}
	assert(!Ignores(opponent.refID,&npc));
	assert(!Ignores(car.refID,nullptr));
	assert(!IgnorePair(nullptr,&b));
	b.owner=nullptr; assert(!IgnorePair(&a,&b));
	b.owner=&npc;
	Bind(car.refID,200);
	assert(!Ignores(hull.refID,&npc));
	assert(Ignores(200,&npc));
	Forget(car.refID); assert(!Ignores(200,&npc));
	//one-body cars have identical vehicle and hull ids
	Bind(100,100); assert(Ignores(100,&npc)); Forget(100); assert(!Ignores(100,&npc));
	for (unsigned i=0;i<RaceCore::kRacers;++i) Bind(100+i,200+i);
	Bind(999,998); assert(!Ignores(999,&npc));
	for (unsigned i=0;i<RaceCore::kRacers;++i) assert(Ignores(100+i,&npc) && Ignores(200+i,&npc));
	Reset();
	for (unsigned i=0;i<RaceCore::kRacers;++i) assert(!Ignores(100+i,&npc) && !Ignores(200+i,&npc));
	std::atomic<bool> done{false};
	std::thread worker([&] { while (!done.load()) { IgnorePair(&a,&b); assert(!Ignores(777,&npc)); } });
	for (unsigned i=0;i<10000;++i) { Bind(100,101); Bind(100,200); Forget(100); Reset(); }
	done.store(true); worker.join();
	puts("PASS living NPC/creature contacts, ragdolls, both body orders, child shapes, corpses, vehicles, walls, hull replacement, one-body, full grid, reset and concurrent publication");
}
