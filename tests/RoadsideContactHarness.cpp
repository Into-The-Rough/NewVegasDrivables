#define main ExistingBumperRegressionMain
#include "BumperContactsHarness.cpp"
#undef main

static void ForgetCar() { Drivables::BumperContacts::Forget(1); }

int main()
{
	using namespace Drivables;
	using namespace Drivables::BumperContacts;
	s_live = true; s_hkImpScale = 2;
	Fixture car(1,0xAF3), plant(2,0);
	hkpRigidBody rigid, yucca, wrong;
	plant.ref.hull = false; plant.ref.physics = &yucca;
	At(car,rigid,0,0,0);
	propOwner = &plant.ref; propBody = (UInt8*)&yucca;
	const float units = HavokBody::kVelScale * 70 * s_hkImpScale;
	auto fresh = [&] {
		Reset();
		At(car, rigid, 0, 0, 0);
		now += 200;
		propQueries = propAttempts = propBreaks = propGiveBacks = 0;
		propPending = propPreparing = false;
		rigid.motion.linVelocity = {0, 0, 0};
	};
	//a hull keeps sqrt((E - W) / E) of its pre-impact closing speed along the struck normal
	auto retained = [&](float speed, float mass, float work) {
		float energy = .0005f * mass * speed * speed;
		return speed * sqrtf((energy - work) / energy);
	};
	//the solver has stopped the hull between the callback and the main-thread drain
	auto stopped = [&](hkpRigidBody& hull) {
		hull.motion.linVelocity = {0, 0, 0};
	};
	fresh();
	//recorded old rusty end contact; the old horizontal rays missed with 16.853 kj available
	rigid.motion.linVelocity = {4.67f * units, 0, 0};
	for (int i=0;i<12;++i) Inject(rigid,yucca,178.3f,31.1f,60.4f,-1,0,0,4.67f);
	stopped(rigid);
	Flush();
	assert(propQueries==1 && propBreaks==1 && fabsf(propEnergy-16.356675f)<.001f);
	assert(propGiveBacks == 1 && fabsf(rigid.motion.linVelocity.x / units - retained(4.67f, 1500, .05f)) < .001f);
	assert(rigid.motion.linVelocity.y == 0 && rigid.motion.linVelocity.z == 0 && rigid.motion.linVelocity.x < 4.67f * units);
	//one coalesced hit gives back once
	Flush();
	assert(propGiveBacks == 1);
	assert(!Bumpers::Find(1,0xAF3));
	fresh();
	rigid.motion.linVelocity = {.8f * units, 0, 0};
	Inject(rigid, yucca, 178, 31, 60, -1, 0, 0, .8f);
	stopped(rigid);
	Flush();
	assert(propBreaks==1 && fabsf(propEnergy-.48f)<.0001f);
	assert(fabsf(rigid.motion.linVelocity.x / units - retained(.8f, 1500, .05f)) < .0001f);
	//never past the hull's own pre-impact normal speed, whatever the point's closing speed
	fresh();
	rigid.motion.linVelocity = {2 * units, 7 * units, 0};
	Inject(rigid, yucca, 178, 31, 60, -1, 0, 0, 4.67f);
	stopped(rigid);
	Flush();
	assert(propBreaks == 1 && fabsf(rigid.motion.linVelocity.x / units - 2 * sqrtf((16.356675f - .05f) / 16.356675f)) < .0001f);
	assert(rigid.motion.linVelocity.y == 0);
	//a solver that left more than the kept share is never braked or pushed further
	fresh();
	rigid.motion.linVelocity = {4.67f * units, 0, 0};
	Inject(rigid, yucca, 178, 31, 60, -1, 0, 0, 4.67f);
	Flush();
	assert(propBreaks == 1 && !propGiveBacks && rigid.motion.linVelocity.x == 4.67f * units);
	//a partial stop gets the rest of the kept share, not the whole of it again
	fresh();
	rigid.motion.linVelocity = {4.67f * units, 0, 0};
	Inject(rigid, yucca, 178, 31, 60, -1, 0, 0, 4.67f);
	rigid.motion.linVelocity = {units, 0, 0};
	Flush();
	assert(fabsf(rigid.motion.linVelocity.x / units - retained(4.67f, 1500, .05f)) < .001f);
	//rear strike, the kept speed points back along the hull's own travel
	fresh();
	rigid.motion.linVelocity = {-4.67f * units, 0, 0};
	Inject(rigid, yucca, -235, 31, 60, 1, 0, 0, 4.67f);
	stopped(rigid);
	Flush();
	assert(propBreaks == 1 && fabsf(rigid.motion.linVelocity.x / units + retained(4.67f, 1500, .05f)) < .001f);
	//the hull as the event's second body
	fresh();
	rigid.motion.linVelocity = {4.67f * units, 0, 0};
	Inject(yucca, rigid, 178, 31, 60, 1, 0, 0, 4.67f);
	stopped(rigid);
	Flush();
	assert(propBreaks == 1 && fabsf(rigid.motion.linVelocity.x / units - retained(4.67f, 1500, .05f)) < .001f);
	//a sign whose replacement is loading with its collision off is accepted and gives back
	fresh();
	propPreparing = true;
	rigid.motion.linVelocity = {4.67f * units, 0, 0};
	Inject(rigid, yucca, 178, 31, 60, -1, 0, 0, 4.67f);
	stopped(rigid);
	Flush();
	assert(propGiveBacks == 1 && fabsf(rigid.motion.linVelocity.x / units - retained(4.67f, 1500, .05f)) < .001f);
	//a prop already pending, unlisted or below threshold gives nothing back
	fresh();
	propPending = true;
	rigid.motion.linVelocity = {4.67f * units, 0, 0};
	Inject(rigid, yucca, 178, 31, 60, -1, 0, 0, 4.67f);
	stopped(rigid);
	Flush();
	assert(propAttempts == 1 && !propBreaks && !propGiveBacks && rigid.motion.linVelocity.x == 0);
	fresh();
	propListed = false;
	rigid.motion.linVelocity = {4.67f * units, 0, 0};
	Inject(rigid, yucca, 178, 31, 60, -1, 0, 0, 4.67f);
	stopped(rigid);
	Flush();
	assert(propAttempts == 1 && !propGiveBacks && rigid.motion.linVelocity.x == 0);
	propListed = true;
	//the hull is resolved afresh after the break, a forgotten binding gets nothing
	fresh();
	rigid.motion.linVelocity = {4.67f * units, 0, 0};
	onPropBreak = ForgetCar;
	Inject(rigid, yucca, 178, 31, 60, -1, 0, 0, 4.67f);
	stopped(rigid);
	Flush();
	onPropBreak = nullptr;
	assert(propBreaks == 1 && !propGiveBacks && rigid.motion.linVelocity.x == 0);
	fresh();propBody=nullptr;RoadsideSigns::recoveredOwner=&plant.ref;
	Inject(rigid,yucca,138.1f,16.8f,104.2f,-1,0,0,15.813f);Flush();
	assert(propQueries==2 && propBreaks==1 && propEnergy>180);
	propBody=(UInt8*)&yucca;RoadsideSigns::recoveredOwner=nullptr;
	fresh();
	rigid.motion.linVelocity = {.4f * units, 0, 0};
	Inject(rigid, yucca, 178, 31, 60, -1, 0, 0, .4f);
	stopped(rigid);
	Flush();
	assert(propAttempts==1 && propBreaks==0 && fabsf(propEnergy-.12f)<.0001f);
	assert(!propGiveBacks && rigid.motion.linVelocity.x == 0);
	fresh(); Inject(rigid,yucca,178,31,60,-1,0,0,4.67f); now+=126; Flush(); assert(propQueries==0);
	fresh(); Inject(rigid,yucca,178,31,60,-1,0,0,4.67f); Forget(1); Flush(); assert(propQueries==0);
	fresh(); Inject(rigid,yucca,178,31,60,-1,0,0,4.67f); propBody=(UInt8*)&wrong; Flush();
	assert(propQueries==2 && propAttempts==0); propBody=(UInt8*)&yucca;
	fresh(); Inject(rigid,yucca,178,31,60,-1,0,0,4.67f); yucca.group=12; Flush();
	assert(propAttempts==0); yucca.group=0;
	fresh(); Inject(rigid,yucca,178,31,60,-1,0,0,4.67f); yucca.cdBody.shape=&wrong.shape; Flush();
	assert(propAttempts==0); yucca.cdBody.shape=&yucca.shape;
	fresh(); Inject(rigid,yucca,178,31,60,-1,0,0,4.67f); yucca.pWorld=(void*)2; Flush();
	assert(propAttempts==0); yucca.pWorld=(void*)1;
	fresh(); Inject(rigid,yucca,178,31,60,-1,0,0,4.67f); propActor=2; Flush(); assert(propAttempts==0); propActor=0;
	fresh(); Inject(rigid,yucca,178,31,60,-1,0,0,4.67f); propOwner=nullptr; Flush(); assert(propAttempts==0); propOwner=&plant.ref;
	fresh(); Inject(rigid,yucca,178,31,60,-1,0,0,4.67f); propListed=false; Flush(); assert(propBreaks==0); propListed=true;
	fresh(); Inject(rigid,yucca,178,31,60,-1,0,0,4.67f); onPropBreak=ReenterContact; Flush();
	assert(propQueries==1 && propBreaks==1); onPropBreak=nullptr;
	fresh(); Inject(rigid,yucca,178,31,60,-1,0,0,4.67f); Reset(); Flush(); assert(propQueries==0);
	fresh();
	Inject(rigid,yucca,178,31,60,-1,0,0,4.67f,8);
	Inject(rigid,yucca,178,31,60,-1,0,0,-4.67f);
	Inject(rigid,yucca,178,31,60,0,0,1,4.67f);
	Inject(rigid,yucca,0,75,60,0,-1,0,4.67f);
	Inject(rigid,yucca,0,31,60,-1,0,0,4.67f);
	Flush(); assert(propQueries==0);
	fresh(); Inject(yucca,rigid,178,31,60,1,0,0,4.67f); Flush(); assert(propBreaks==1);
	fresh(); Inject(rigid,yucca,-235,31,60,1,0,0,4.67f); Flush(); assert(propBreaks==1);
	fresh(); At(car,rigid,66000,117000,1.5707963f,2);
	Inject(rigid,yucca,65937.8f,117356.6f,120.8f,0,-1,0,4.67f); Flush(); assert(propBreaks==1);
	{
		Fixture tank(3,0xC66); hkpRigidBody hull;
		assert(!HasContactDamage(tank.ref.profile));
		config.mass=42000;
		auto tankFresh = [&] { fresh(); At(tank,hull,0,0,0); };
		constexpr float oneMph=.44704f;
		tankFresh(); Inject(hull,yucca,178,31,60,-1,0,0,oneMph); Flush();
		assert(propBreaks==1 && fabsf(propEnergy-4.196740f)<.0001f);
		tankFresh(); Inject(yucca,hull,178,31,60,1,0,0,oneMph); Flush(); assert(propBreaks==1);
		tankFresh(); Inject(hull,yucca,-235,31,60,1,0,0,oneMph); Flush(); assert(propBreaks==1);
		tankFresh(); Inject(hull,yucca,178,31,60,-1,0,0,0); Flush(); assert(propQueries==0);
		tankFresh(); Inject(hull,yucca,178,31,60,-1,0,0,oneMph,HavokContact::Properties::kDisabled);
		Flush(); assert(propQueries==0);
		tankFresh(); propListed=false; Inject(hull,yucca,178,31,60,-1,0,0,oneMph);
		Flush(); assert(propAttempts==1 && propBreaks==0); propListed=true;
		tankFresh(); Inject(hull,yucca,178,31,60,-1,0,0,10);
		BumperContact::Contact damage[BumperContact::kPending];
		assert(s_mail.Drain(damage)==0);
		Flush(); assert(propBreaks==1);
		//recorded 42 t tank on a 22 kg stop sign, the sign takes 1.5 kj of its energy
		propSpec.breakEnergyKJ = 1.5f;
		propSpec.impactWorkKJ = 1.5f;
		hull.motion.bodyMassInv = 1.0f / 42000;
		tankFresh();
		hull.motion.linVelocity = {5.97f * units, 0, 0};
		Inject(hull, yucca, 178, 31, 60, -1, 0, 0, 5.97f);
		stopped(hull);
		Flush();
		float tankKept = hull.motion.linVelocity.x / units;
		assert(propBreaks == 1 && propGiveBacks == 1 && fabsf(tankKept - retained(5.97f, 42000, 1.5f)) < .001f);
		assert(tankKept > 5.96f && tankKept < 5.97f);
		config.mass=1500; Reset();
		//a 1.5 t car at 2 m/s on the same sign spends half its energy on it
		fresh();
		rigid.motion.linVelocity = {2 * units, 0, 0};
		Inject(rigid, yucca, 178, 31, 60, -1, 0, 0, 2);
		stopped(rigid);
		Flush();
		float carKept = rigid.motion.linVelocity.x / units;
		assert(propBreaks == 1 && fabsf(carKept - retained(2, 1500, 1.5f)) < .0001f && fabsf(carKept - sqrtf(2)) < .001f);
		//work at or past the energy keeps nothing, no energy keeps everything, never negative or past the kept share
		assert(RoadsideContact::Retain(3, 3) == 0 && RoadsideContact::Retain(3, 4) == 0 && RoadsideContact::Retain(0, 1) == 1);
		assert(RoadsideContact::GiveBack(10, 0, 0) == 0 && RoadsideContact::GiveBack(10, 9, .5f) == 0);
		assert(RoadsideContact::GiveBack(10, -3, .5f) == 5 && RoadsideContact::GiveBack(-10, 0, .5f) == 0);
		propSpec.breakEnergyKJ = .3f;
		propSpec.impactWorkKJ = .05f;
		Reset();
	}
	//coalescing cannot renew a strong impact with weaker resting samples
	RoadsideContact::Queue queue;
	RoadsideContact::Hit hit; hit.vehicle.refID=1; hit.vehicle.epoch=1; hit.other=2; hit.closing=10; hit.tick=100;
	queue.Push(hit); hit.closing=1; hit.tick=200; queue.Push(hit);
	RoadsideContact::Hit out[RoadsideContact::kPending];
	assert(queue.Drain(out)==1 && out[0].tick==100 && out[0].closing==10);
	hit.tick=0xFFFFFFF0; hit.closing=10; queue.Push(hit); hit.tick=5; hit.closing=1; queue.Push(hit);
	assert(queue.Drain(out)==1 && out[0].tick==0xFFFFFFF0);
	for(unsigned i=1;i<20;++i){hit.other=i;queue.Push(hit);} assert(queue.Drain(out)==RoadsideContact::kPending);
	puts("roadside contact PASS: kept speed sqrt((E-W)/E) of pre-impact closing on break or accepted sign, heavy and light hulls, never above pre-impact, none when rejected, once per hit");
	puts("roadside contact PASS: recorded hit, tank at 1 mph, low speed, pre-impact energy, identity, expiry, dedup, reentry, transforms, filtering and bounded queue");
}
