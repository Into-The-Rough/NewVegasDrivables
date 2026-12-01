#define SUPPORT_CONTACT_DIAGNOSTICS_TEST
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <thread>
#include <vector>
#include <atomic>

using UInt8 = unsigned char;
using UInt32 = unsigned;
using SInt32 = int;
struct NiVector3 {
	float x = 0, y = 0, z = 0;
	NiVector3() = default;
	NiVector3(float a, float b, float c) : x(a), y(b), z(c) {}
};
struct NiAVObject {};
class TESForm {
public:
	unsigned refID = 0;
	bool reference = false;
	bool GetIsReference() const { return reference; }
};
class TESObjectCELL : public TESForm {
public:
	enum { kState_Attached = 6 };
	unsigned loadingStage = kState_Attached;
};
struct hkpMotion {
	enum { kMotionType_FixedRigid = 5 };
	unsigned type = 1;
	struct {
		struct {
			struct { float cr[3][4] = {{1,0,0,0},{0,1,0,0},{0,0,1,0}}; } rotation;
			NiVector3 translation;
		} transform;
	} motionState;
};
class hkpRigidBody {
public:
	void* pWorld = reinterpret_cast<void*>(1);
	hkpMotion motion;
};
class TESObjectREFR : public TESForm {
public:
	TESForm* baseForm = nullptr;
	TESObjectCELL* parentCell = nullptr;
	bool deleted = false;
	hkpRigidBody* body = nullptr;
	bool IsDeleted() const { return deleted; }
};
namespace HavokContact { struct Point { float position[4], normal[4]; }; }
static unsigned tickNow = 100, rays = 0;
static unsigned GetTickCount() { return tickNow; }
static std::vector<std::string> lines;
void Log(const char* fmt, ...)
{
	char buffer[2048];
	va_list args;
	va_start(args, fmt);
	std::vsnprintf(buffer, sizeof(buffer), fmt, args);
	va_end(args);
	lines.emplace_back(buffer);
}
static TESObjectREFR* liveVehicle = nullptr;
static TESObjectREFR* liveProxy = nullptr;
namespace Drivables {
	static TESForm* LookupForm(unsigned id) {
		if (liveVehicle && id == liveVehicle->refID) return liveVehicle;
		if (liveProxy && id == liveProxy->refID) return liveProxy;
		return nullptr;
	}
	static UInt8* HkResolveBodyByID(unsigned id, UInt8** wrapper, NiAVObject** root,
		TESObjectREFR** ref) {
		assert(wrapper && root);
		static NiAVObject node;
		*wrapper = nullptr;
		*root = nullptr;
		*ref = nullptr;
		if (!liveProxy || id != liveProxy->refID || !liveProxy->body) return nullptr;
		*wrapper = reinterpret_cast<UInt8*>(liveProxy);
		*root = &node;
		*ref = liveProxy;
		return reinterpret_cast<UInt8*>(liveProxy->body);
	}
}
#include "../drivables/SceneQueries.h"
static hkpRigidBody* rayBody = nullptr;
static NiVector3 rayNormal {0, 0, 1};
static float rayFraction = .5f;
static bool rayHit = true, rayComplete = true;
static void (*rayCallback)() = nullptr;
static Drivables::SceneQueries::RayRequest lastRay;
namespace Drivables::SceneQueries {
	bool ProbeRay(const Context&, const RayRequest& request, const RayOutputs& out) {
		++rays;
		assert(!request.skipDriveBody && !out.owner && !out.actorRefID && !out.material && !out.support);
		lastRay = request;
		if (rayCallback) rayCallback();
		*out.fraction = rayFraction;
		*out.body = reinterpret_cast<UInt8*>(rayBody);
		*out.normal = rayNormal;
		*out.complete = rayComplete;
		return rayHit;
	}
}
namespace Drivables::SupportDiagnostics { bool Enabled() { return true; } }
#include "../drivables/SupportContactDiagnostics.cpp"
using namespace SupportContactDiagnostic;
using namespace Drivables::SupportContactDiagnostics;

static bool Close(float a, float b) { return std::fabs(a-b) < .0001f; }
struct Fixture {
	TESObjectCELL cell;
	TESForm base;
	TESObjectREFR vehicle, proxy;
	hkpRigidBody hull, ground;
	Fixture() {
		cell.refID = 10;
		base.refID = 20;
		vehicle.refID = 1;
		proxy.refID = 2;
		vehicle.reference = proxy.reference = true;
		vehicle.baseForm = proxy.baseForm = &base;
		vehicle.parentCell = proxy.parentCell = &cell;
		proxy.body = &hull;
		ground.motion.type = hkpMotion::kMotionType_FixedRigid;
		liveVehicle = &vehicle;
		liveProxy = &proxy;
		rayBody = &ground;
		rayNormal = {0, 0, 1};
		rayHit = rayComplete = true;
		rayFraction = .5f;
		rayCallback = nullptr;
		rays = 0;
		lines.clear();
		tickNow = 100;
		Reset();
		s_mail.Drain(0, s_batch);
		s_mail.TakeDrops();
		s_totals = {};
		s_worstSize = 0;
		s_reportTick = tickNow;
		s_rayFrame = s_raysThisFrame = 0;
		Bind(&vehicle, proxy.refID, &hull, 10, (7u<<16)|37);
	}
	void Add(bool rejected=false, bool prior=false, bool toi=false) {
		HavokContact::Point point {{1,2,3,0}, {0,0,1,.1f}};
		Capture(&hull, &ground, &point, true, rejected, prior, toi);
	}
};

static void GeometryContract()
{
	const float normals[][3] = {{0,0,1},{0,0,-1},{1,0,0},{.6f,.8f,0}};
	for (const auto& n : normals) for (float gap : {-.2f, 0.f, .3f}) {
		Sample a, b;
		a.gap = b.gap = gap;
		b.oursIsA = false;
		for (unsigned i=0;i<3;++i) {
			a.position[i] = 10.f + i;
			a.normal[i] = n[i];
			b.position[i] = a.position[i] + n[i]*gap;
			b.normal[i] = -n[i];
		}
		Geometry ga, gb;
		assert(GroundRay(a, ga) && GroundRay(b, gb));
		for (unsigned i=0;i<3;++i) {
			assert(Close(ga.ground[i], (10.f+i)*HavokUnits::kGameUnitsPerPosition));
			assert(Close(ga.ground[i],gb.ground[i]));
			assert(Close(ga.from[i],gb.from[i]) && Close(ga.to[i],gb.to[i]));
			assert(Close(ga.normal[i],gb.normal[i]));
		}
		float angle;
		assert(Angle(ga.normal,n,angle) && angle<.03f);
		float backwards[] = {-n[0],-n[1],-n[2]};
		assert(Angle(ga.normal,backwards,angle) && angle>179.97f);
	}
	Sample invalid;
	Geometry geometry;
	assert(!GroundRay(invalid,geometry));
	invalid.normal[2]=1;
	invalid.gap=std::numeric_limits<float>::quiet_NaN();
	assert(!GroundRay(invalid,geometry));
	invalid.gap=0;invalid.normal[2]=2;
	assert(!GroundRay(invalid,geometry));
}

static void MailboxContract()
{
	Mailbox mail;
	Sample disabled;
	assert(!mail.Active());
	assert(!mail.Push(1,2,disabled,[]{assert(false);return 0u;}));
	assert(mail.TakeDrops().unbound==0);
	Binding binding;
	binding.body=1;binding.world=2;binding.refID=3;binding.frame=10;
	assert(mail.Bind(binding));
	Sample sample;
	sample.position[0]=42;
	for(unsigned i=0;i<kCapacity;++i) assert(mail.Push(1,2,sample,[]{return 20u;}));
	assert(!mail.Push(1,2,sample,[]{assert(false);return 0u;}));
	Sample batch[kCapacity];
	assert(mail.Drain(10,batch)==0);
	assert(mail.Drain(11,batch)==kCapacity);
	assert(batch[0].position[0]==42 && batch[0].tick==20);
	assert(mail.TakeDrops().full==1);
	assert(mail.Push(1,2,sample,[]{return 20u;}));
	mail.Reset();
	assert(mail.Drain(11,batch)==0 && mail.TakeDrops().epoch==1);
	assert(mail.Bind(binding));
	std::atomic<bool> locked{false}, release{false};
	std::thread producer([&] {
		mail.Push(1,2,sample,[&] {
			locked.store(true);
			while(!release.load()) std::this_thread::yield();
			return 20u;
		});
	});
	while(!locked.load()) std::this_thread::yield();
	assert(!mail.Push(1,2,sample,[]{assert(false);return 0u;}));
	assert(mail.Drain(11,batch)==0);
	assert(!mail.Bind(binding));
	mail.Reset();
	release.store(true);
	producer.join();
	assert(mail.Drain(11,batch)==0);
	Drops drops=mail.TakeDrops();
	assert(drops.busy==1 && drops.drainBusy==1 && drops.publishBusy==1 && drops.epoch==1);
	assert(mail.Bind(binding));
	std::atomic<unsigned> accepted{0};
	std::vector<std::thread> producers;
	for(unsigned p=0;p<8;++p) producers.emplace_back([&,p] {
		for(unsigned i=0;i<1000;++i) {
			Sample input;
			input.position[0]=float(p*1000+i);
			input.position[1]=-input.position[0];
			if(mail.Push(1,2,input,[]{return 50u;})) ++accepted;
		}
	});
	for(auto& thread:producers) thread.join();
	unsigned count=mail.Drain(11,batch);
	drops=mail.TakeDrops();
	assert(count==accepted && count<=kCapacity && count+drops.busy+drops.full==8000);
	for(unsigned i=0;i<count;++i) assert(batch[i].position[0]==-batch[i].position[1]);
	Sample wrap;
	wrap.tick=0xFFFFFFF0u;wrap.binding.frame=0xFFFFFFFEu;
	assert(!Stale(wrap,1,10));
	assert(Stale(wrap,1,300));
}

static void EnergyContactContract()
{
	Fixture f;
	FrameContacts snapshot;
	auto copy = [&](unsigned frame = 11) {
		CopyFrame(frame, reinterpret_cast<std::uintptr_t>(&f.hull),
			reinterpret_cast<std::uintptr_t>(f.hull.pWorld), f.vehicle.refID, f.proxy.refID, snapshot);
	};
	copy(999);
	assert(!snapshot.available && snapshot.count == 0);
	auto& pose = f.hull.motion.motionState.transform;
	pose.translation = {10,20,30};
	const float rotated[3][4] = {{0,1,0,0},{-1,0,0,0},{0,0,1,0}};
	std::memcpy(pose.rotation.cr, rotated, sizeof(rotated));
	HavokContact::Point a {{8,17,34,0},{0,0,1,.5f}};
	HavokContact::Point b {{8,17,34.5f,0},{0,0,-1,.5f}};
	Capture(&f.hull,&f.ground,&a,true,false,false,false);
	Capture(&f.hull,&f.ground,&b,false,false,false,false);
	pose.translation = {99,99,99};
	tickNow = 116;
	Update(11);
	copy();
	assert(snapshot.available && snapshot.total == 2 && snapshot.count == 2 && snapshot.older == 0);
	for (unsigned i = 0; i < 2; ++i) {
		const auto& c = snapshot.contacts[i];
		float local[3];
		assert(LocalHullPoint(c.sample,local));
		const float scale = HavokUnits::kGameUnitsPerPosition;
		assert(Close(local[0],-3*scale) && Close(local[1],2*scale) && Close(local[2],4.5f*scale));
		assert(c.ray.matched && c.ray.frame == 11 && snapshot.tick - c.sample.tick == 16);
	}
	//a saved loss retains its copied evidence after the next drain
	FrameContacts retained = snapshot;
	Update(12);
	copy(12);
	assert(snapshot.available && !snapshot.count && retained.count == 2);
	assert(retained.contacts[0].sample.origin[0] == 10);
	Bind(&f.vehicle,f.proxy.refID,&f.hull,12,37);
	for (unsigned i = 0; i < kEnergyContacts + 3; ++i) f.Add();
	rayHit = false;
	Update(13);
	copy(13);
	assert(snapshot.total == kEnergyContacts + 3 && snapshot.count == kEnergyContacts);
	assert(!snapshot.contacts[0].ray.matched);
	CopyFrame(13,42,reinterpret_cast<std::uintptr_t>(f.hull.pWorld),
		f.vehicle.refID,f.proxy.refID,snapshot);
	assert(snapshot.count == 0);
	Reset();
	copy(13);
	assert(snapshot.count == 0);
	Bind(&f.vehicle,f.proxy.refID,&f.hull,13,37);
	f.Add();
	Update(15);
	copy(15);
	assert(snapshot.total == 0 && snapshot.count == 0 && snapshot.older == 1);
	//reset during a ray invalidates even the already drained evidence
	Bind(&f.vehicle,f.proxy.refID,&f.hull,15,37);
	f.Add();
	rayCallback = [] { Reset(); };
	Update(16);
	copy(16);
	assert(snapshot.count == 0);
}

static void RuntimeContract()
{
	{
		Reset();
		s_mail.Drain(0,s_batch);
		s_mail.TakeDrops();
		s_totals={};s_worstSize=0;s_reportTick=0;
		lines.clear();
		tickNow=2000;
		Capture(reinterpret_cast<hkpRigidBody*>(1),reinterpret_cast<hkpRigidBody*>(2),
			reinterpret_cast<HavokContact::Point*>(3),true,false,false,false);
		Update(1);
		assert(lines.empty() && s_mail.TakeDrops().unbound==0);
	}
	{
		Fixture f;
		Reset();f.Add();tickNow=1100;Update(11);
		assert(!rays && lines.empty() && s_mail.TakeDrops().unbound==0);
	}
	{
		Fixture f;
		hkpRigidBody otherHull;
		HavokContact::Point point {{1,2,3,0},{0,0,1,.1f}};
		Capture(&otherHull,&f.ground,&point,true,false,false,false);
		tickNow=1100;Update(11);
		assert(!rays && lines.size()==1 && lines[0].find("unbound=1 ")!=std::string::npos);
	}
	{
		Fixture f;
		HavokContact::Point point {{1,2,3,0},{0,0,1,.1f}};
		Capture(&f.hull,&f.ground,&point,true,false,false,false);
		point.position[0]=999;
		point.normal[2]=-1;
		Update(10);
		assert(!rays && lines.empty());
		tickNow=116;
		Update(11);
		assert(rays==1 && s_totals.matched==1 && s_worstSize==1);
		assert(Close(lastRay.from.x,HavokUnits::kGameUnitsPerPosition));
		assert(s_worst[0].ageMs==16 && s_worst[0].ageFrames==1);
		assert(lastRay.filterInfo==((7u<<16)|37));
	}
	{
		Fixture f;
		for(unsigned i=0;i<8;++i) f.Add(i&1,i&2,i&4);
		assert(!rays && lines.empty());
		Update(11);
		assert(s_totals.samples==8 && s_totals.baselineReject==4 && s_totals.priorReject==4 && s_totals.toi==4);
		assert(s_totals.positiveGap==8 && s_totals.nonpositiveGap==0);
		assert(s_totals.matched==8 && s_worstSize==4);
		tickNow=1100;Update(12);
		assert(lines.size()==5);
		assert(lines[0].find("max_drain_us=")!=std::string::npos);
		assert(lines[1].find("bind_frame=10 sample_tick=100 probe_frame=11")!=std::string::npos);
		Update(12);Update(13);
		assert(lines.size()==5);
	}
	{
		Fixture f;
		for(unsigned i=0;i<kCapacity+9;++i) f.Add();
		Update(11);
		assert(rays==kRaysPerFrame && s_totals.budget==kCapacity-kRaysPerFrame);
		assert(s_mail.TakeDrops().full==9);
		f.Add();Update(11);
		assert(rays==kRaysPerFrame && s_totals.budget==kCapacity-kRaysPerFrame+1);
	}
	{
		Fixture f;f.Add();tickNow+=kMaxAgeMs+1;Update(11);
		assert(!rays && s_totals.stale==1);
	}
	{
		Fixture f;f.Add();Update(10+kMaxAgeFrames+1);
		assert(!rays && s_totals.stale==1);
	}
	{
		Fixture f;f.Add();f.base.refID=99;Update(11);
		assert(!rays && s_totals.rebound==1);
	}
	{
		Fixture f;f.Add();f.proxy.body=nullptr;Update(11);
		assert(!rays && s_totals.rebound==1);
	}
	{
		Fixture f;f.Add();f.cell.loadingStage=4;Update(11);
		assert(!rays && s_totals.rebound==1);
	}
	{
		Fixture f;f.Add();Reset();Bind(&f.vehicle,f.proxy.refID,&f.hull,10,37);Update(11);
		assert(!rays && s_mail.TakeDrops().epoch==1);
	}
	{
		Fixture f;f.Add();rayCallback=[]{Update(11);Reset();liveProxy=nullptr;};Update(11);
		assert(rays==1 && s_totals.rebound==1 && s_totals.matched==0 && !s_updating);
	}
	{
		Fixture f;f.Add();rayCallback=[]{liveVehicle->baseForm=nullptr;};Update(11);
		assert(rays==1 && s_totals.rebound==1 && !s_totals.matched);
	}
	{
		Fixture f;
		HavokContact::Point point {{1,2,3,0},{0,0,-1,-.1f}};
		Capture(&f.hull,&f.ground,&point,false,true,false,true);
		Update(11);
		assert(s_totals.nonpositiveGap==1 && s_totals.matched==1 && s_totals.maximumAngle<.01f);
	}
	{
		Fixture f;f.Add();rayCallback=[]{tickNow+=kMaxAgeMs+1;};Update(11);
		assert(rays==1 && s_totals.stale==1 && s_totals.matched==0);
	}
	{
		Fixture f;f.Add();rayHit=false;Update(11);assert(s_totals.miss==1);
	}
	{
		Fixture f;f.Add();rayComplete=false;Update(11);assert(s_totals.incomplete==1);
	}
	{
		Fixture f;f.Add();rayBody=&f.hull;Update(11);assert(s_totals.self==1);
	}
	{
		Fixture f;f.Add();hkpRigidBody different;rayBody=&different;Update(11);assert(s_totals.otherBody==1);
	}
	{
		Fixture f;f.Add();rayNormal={0,0,-1};Update(11);assert(s_totals.maximumAngle>179.99f);
	}
	{
		Fixture f;f.Add();rayNormal={0,0,0};Update(11);assert(s_totals.invalid==1);
	}
	{
		Fixture f;f.ground.motion.type=1;f.Add();Update(11);assert(!rays && !s_totals.samples);
	}
}

int main()
{
	GeometryContract();
	MailboxContract();
	RuntimeContract();
	EnergyContactContract();
	std::puts("support contact diagnostic contracts passed");
}
