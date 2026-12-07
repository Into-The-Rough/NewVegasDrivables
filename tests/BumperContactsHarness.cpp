#define BUMPER_MESH_TEST
#define BUMPER_CONTACTS_TEST
#include "BumpersHarness.cpp"
#include <thread>
#include <atomic>
#include "RoadsideContactStubs.h"

constexpr unsigned LAYER_BIPED=8;
namespace Drivables {constexpr float kGameUnitsPerHavok=7;}
namespace HavokContact {
	struct Point {float position[4]={},normal[4]={};};
	struct Properties {static constexpr unsigned kDisabled=8;unsigned flags=0;};
	struct Event {
		enum Type {kToi,kExpandManifold,kManifold};
		unsigned source=0;hkpRigidBody* body[2]={};void* manager=nullptr;unsigned type=2;
		Point* point=nullptr;Properties* properties=nullptr;float* separatingVelocity=nullptr;
	};
}
#include "../drivables/BumperContacts.cpp"
namespace Drivables::BodyDeformation {
	static unsigned planeContacts=0;
	void QueueContact(const BumperContact::Contact& c,unsigned side,float) {
		if(c.vehicle[side].profile==PlaneDamagePolicy::kProfile) ++planeContacts;
	}
	bool Supports(unsigned profile) { return profile==0xB10||profile==PlaneDamagePolicy::kProfile; }
	void Rebind(TESObjectREFR*) {}
}
namespace Drivables::PlaneDamage {
	static unsigned planeContacts=0;
	void Track(unsigned) {}
	void QueueContact(const BumperContact::Contact& c,unsigned side,float) {
		if(c.vehicle[side].profile==PlaneDamagePolicy::kProfile) ++planeContacts;
	}
}
namespace Drivables::Plane {
	static unsigned contacts=0;
	void ReportContact(UInt32,std::uintptr_t,float speed) { assert(speed>0);++contacts; }
}

#ifdef REAR_LIGHT_CONTACT_TEST
#define REAR_LIGHTS_TEST
namespace Drivables { static void PlayVehicleSound(const char*,float=1) {} }
#include "../drivables/RearLights.cpp"
#else
namespace Drivables::RearLights {
	Shot CaptureCrash(TESObjectREFR*, unsigned) { return {}; }
	void ApplyShot(const Shot&, const char*) {}
}
#endif

static float doorHits[3][2] = {};
static float bootHits[3] = {};
namespace Drivables::Boots {
	void Hit(const BumperContact::Binding& binding, float damage) {
		if (BumperContacts::ResolveCurrent(binding) && binding.refID < 3) bootHits[binding.refID] += damage;
	}
}
namespace Drivables::DoorCrash {
	void Apply(const BumperContact::Binding& binding, unsigned side, float damage) {
		if (BumperContacts::ResolveCurrent(binding) && binding.refID < 3)
			doorHits[binding.refID][side] += damage;
	}
}

static void At(Fixture& f,hkpRigidBody& rigid,float x,float y,float yaw,float scale=1)
{
	f.ref.physics=&rigid;f.root.m_transformWorld.scale=scale;
	f.root.WorldTranslate()={x,y,0};
	float c=cosf(yaw),s=sinf(yaw);
	auto& m=f.root.WorldRotate().cr;
	float matrix[9]={c,-s,0,s,c,0,0,0,1};memcpy(m,matrix,sizeof(matrix));
	auto& t=rigid.motion.motionState.transform;t.translation={x/7,y/7,0,0};
	float columns[3][4]={{c,s,0,0},{-s,c,0,0},{0,0,1,0}};memcpy(t.rotation.cr,columns,sizeof(columns));
	for(unsigned i=0;i<3;++i){
		static const float lo[2][3]={{-252.53f,-87.38f,22},{-186.05f,-93.67f,26}};
		static const float hi[2][3]={{188.48f,87.38f,122.14f},{186.05f,93.67f,130.50f}};
		unsigned shape=f.ref.profile==0xB10;
		rigid.shape.minimum[i]=lo[shape][i]*scale/7;rigid.shape.maximum[i]=hi[shape][i]*scale/7;
	}
	BumperContacts::Bind(&f.ref);
}
static void Inject(hkpRigidBody& a,hkpRigidBody& b,float x,float y,float z,
	float nx,float ny,float nz,float speed,unsigned flags=0,unsigned type=2)
{
	HavokContact::Point p{{x/7,y/7,z/7,0},{nx,ny,nz,0}};
	HavokContact::Properties props;props.flags=flags;
	float separating=-speed*HavokBody::kVelScale*70*Drivables::s_hkImpScale;
	HavokContact::Event ev;ev.body[0]=&a;ev.body[1]=&b;ev.point=&p;ev.properties=&props;
	ev.separatingVelocity=&separating;ev.type=type;
	BumperContacts::Capture(&ev);
}
static void Flush(){BumperContacts::Update();}
static float Damage(unsigned id,unsigned profile,unsigned side){auto s=Bumpers::Find(id,profile);return s?s->damage[side]:0;}
static void ReenterContact(){BumperContacts::Update();}

#ifndef REAR_LIGHT_CONTACT_TEST
int main()
{
	using namespace BumperContacts;
	s_live=true;s_hkImpScale=2;
	{
		Fixture plane(20,PlaneDamagePolicy::kProfile);hkpRigidBody hull,rock;
		rock.layerType=13;rock.motion.type=5;rock.motion.bodyMassInv=0;
		At(plane,hull,0,0,0);
		Inject(hull,rock,0,300,80,0,0,1,13.46f);Flush();
		assert(BodyDeformation::planeContacts==1&&PlaneDamage::planeContacts==1);
		Inject(rock,hull,0,300,80,0,0,-1,13.46f);Flush();
		assert(BodyDeformation::planeContacts==2&&PlaneDamage::planeContacts==2&&Plane::contacts==2);
		Inject(hull,rock,0,300,80,0,0,1,13.46f,HavokContact::Properties::kDisabled);Flush();
		Inject(hull,rock,0,300,80,0,0,1,2);Flush();
		Inject(hull,rock,0,300,80,0,0,1,13.46f);Forget(plane.ref.refID);Flush();
		assert(BodyDeformation::planeContacts==2&&PlaneDamage::planeContacts==2);
		puts("PASS plane-to-rock capture reaches deformation and wing damage on either body side; disabled, gentle and stale contacts rejected");
	}
	Fixture a(1,0xB03),b(2,0xB03);hkpRigidBody ra,rb;
	At(a,ra,0,0,0);At(b,rb,400,0,0);
	{
		hkpRigidBody other;
		other.layerType=29;other.group=0x0799;
		TESForm base;base.refID=0x01001BDB;
		TESObjectREFR actor;actor.refID=0x01001BE6;actor.baseForm=&base;
		actor.typeID=42;actor.flags=0x800;actor.position={38936,24586,-317};
		const float separating=-280;
		CaptureOwners(separating,&other,&ra,&actor,&a.ref);
		CaptureOwners(separating,&other,&ra,&actor,&a.ref);
		other.group=0x079A;
		CaptureOwners(separating,&other,&ra,&actor,&a.ref);
		//queued identities survive actor destruction and distinguish recycled body addresses
		other={};actor={};base={};
		BumperContact::Owners pending[BumperContact::kPending];
		assert(s_mail.DrainOwners(pending)==2);
		assert(pending[0].refID[0]==0x01001BE6&&pending[0].baseID[0]==0x01001BDB);
		assert(pending[0].formType[0]==42&&pending[0].flags[0]==0x800);
		assert(pending[0].position[0][2]==-317&&pending[0].separatingVelocity==separating);
		assert(pending[0].group[0]==0x0799&&pending[1].group[0]==0x079A);
		assert(pending[0].vehicle[1].refID==1&&s_mail.Valid(pending[0]));
		s_mail.Forget(1);assert(!s_mail.Valid(pending[0]));At(a,ra,0,0,0);
		assert(!s_mail.PushOwners(pending[0]));
		other.layerType=29;
		CaptureOwners(1,&other,&ra,nullptr,&a.ref);
		CaptureOwners(std::nanf(""),&other,&ra,nullptr,&a.ref);
		CaptureOwners(separating,nullptr,&ra,nullptr,&a.ref);
		CaptureOwners(separating,&other,&other,nullptr,nullptr);
		other.pWorld=(void*)2;CaptureOwners(separating,&other,&ra,nullptr,&a.ref);
		other.pWorld=ra.pWorld;other.layerType=17;
		CaptureOwners(separating,&other,&ra,nullptr,&a.ref);
		assert(s_mail.DrainOwners(pending)==0);
		other.layerType=29;
		for(unsigned group=0;group<BumperContact::kPending+1;++group){
			other.group=group;CaptureOwners(separating,&ra,&other,&a.ref,nullptr);
		}
		assert(s_mail.DrainOwners(pending)==BumperContact::kPending);
		assert(s_mail.TakeDropped()==1&&pending[0].refID[1]==0);
		CaptureOwners(separating,&ra,&other,&a.ref,nullptr);
		s_mail.Reset();assert(s_mail.DrainOwners(pending)==0);
		At(a,ra,0,0,0);At(b,rb,400,0,0);
		puts("PASS native-resolved owner capture: value lifetime, both groups/sides, epochs, filters, bounds and reset");
	}
	{
		hkpRigidBody ground;
		ground.layerType=17;ground.group=1;ground.motion.type=5;
		ground.motion.bodyMassInv=0;ground.motion.inertia={0,0,0};
		ground.motion.linVelocity={0,0,0};ground.motion.angVelocity={0,0,0};
		ground.motion.motionState.transform.translation={7000,15000,-48,0};
		HavokContact::Point point{{7822,15760,-47.51f,0},{.104f,-.104f,.989f,-.02f}};
		const auto originalPoint=point;
		HavokContact::Properties properties;
		float velocity=-126.33f*HavokBody::kVelScale*70*s_hkImpScale;
		HavokContact::Event event;event.body[0]=&ra;event.body[1]=&ground;
		event.point=&point;event.properties=&properties;event.separatingVelocity=&velocity;
		Capture(&event);
		assert(!memcmp(&point,&originalPoint,sizeof(point))&&properties.flags==0);
		//the unregistered partner is gone before the main-thread drain; only copied values survive
		ground={};point={};
		BumperContact::Contact pending[BumperContact::kPending];
		assert(s_mail.Drain(pending)==1);
		const auto& contact=pending[0];
		assert(contact.vehicle[0].refID==1&&contact.vehicle[1].refID==0);
		assert(contact.layer[1]==17&&contact.motion[1]==5&&contact.group[1]==1);
		assert(contact.position[1][2]==-336&&contact.linear[1][2]==0);
		assert(fabsf(contact.separation+.14f)<.0001f&&contact.normal[0]==.104f);
		assert(contact.linear[0][0]==10&&contact.angular[0][2]==.3f);
		assert(contact.inverseMass[0]==1.0f/1500.0f&&contact.inverseMass[1]==0);
		assert(contact.inverseInertia[0][1]==.2f&&contact.inverseInertia[1][1]==0);
	}
	{
		//only fixed rigid bodies are the world a strike is charged to, a moving keyframed body is a ram
		HullStrike::Strike drained[HullStrike::kPending];
		Strikes().Reset();
		ForeignHits().Reset();
		hkpRigidBody wall;
		wall.layerType = 13;
		wall.motion.type = hkpMotion::kMotionType_FixedRigid;
		wall.motion.bodyMassInv = 0;
		Inject(ra, wall, 175, 0, 35, 1, 0, 0, 10);
		Flush();
		assert(Strikes().Drain(drained) == 1 && drained[0].vehicle.refID == 1 && ForeignHits().Drain(drained) == 0);
		hkpRigidBody lift;
		lift.layerType = 13;
		lift.motion.type = hkpMotion::kMotionType_KeyframedRigid;
		lift.motion.bodyMassInv = 0;
		lift.motion.linVelocity = {10, 0, 0};
		Inject(ra, lift, 175, 0, 35, 1, 0, 0, 10);
		Flush();
		assert(Strikes().Drain(drained) == 0 && ForeignHits().Drain(drained) == 1 && drained[0].vehicle.refID == 1);
		hkpRigidBody crate;
		crate.layerType = 13;
		crate.motion.type = hkpMotion::kMotionType_Box;
		crate.motion.bodyMassInv = 1.0f / 20;
		Inject(ra, crate, 175, 0, 35, 1, 0, 0, 10);
		Flush();
		assert(Strikes().Drain(drained) == 0 && ForeignHits().Drain(drained) == 1);
		Inject(ra, crate, 175, 0, 35, 1, 0, 0, 1);
		Flush();
		assert(Strikes().Drain(drained) == 0 && ForeignHits().Drain(drained) == 0);
		puts("PASS hull strikes: a fixed wall opens a strike, a keyframed or dynamic ram frees it, a gentle touch does neither");
	}
	{
		BumperContact::ImpactReports reports;
		BumperContact::Contact contact;contact.tick=1000;
		//all eight first impacts must be reportable even when they share a frame
		for(unsigned id=1;id<=8;++id){contact.vehicle[0].refID=id;assert(reports.Admit(contact,126.33f));}
		contact.vehicle[0].refID=1;assert(!reports.Admit(contact,126.33f));
		contact.tick=1249;assert(!reports.Admit(contact,126.33f));
		contact.tick=1250;assert(reports.Admit(contact,126.33f));
		contact.tick=999;assert(!reports.Admit(contact,126.33f));
		reports.Forget(1);assert(reports.Admit(contact,126.33f));
		reports.Reset();assert(!reports.Admit(contact,5));
		contact.tick=0xFFFFFFF0;assert(reports.Admit(contact,66.15f));
		contact.tick=250;assert(reports.Admit(contact,66.15f));
	}
	Inject(ra,rb,175,0,35,-1,0,0,5);Flush();assert(Damage(1,0xB03,0)==0);
	for(unsigned i=0;i<4;++i)Inject(ra,rb,175,float(i),35,-1,0,0,10);
	Inject(rb,ra,175,0,35,1,0,0,10);
	onUpdate=ReenterContact;Flush();onUpdate=nullptr;
	assert(Damage(1,0xB03,0)==60&&Damage(2,0xB03,1)==60);
	assert(Damage(1,0xB03,1)==0&&Damage(2,0xB03,0)==0);
	assert(bootHits[1]==0&&bootHits[2]==60);
	now+=20;Inject(ra,rb,175,0,35,-1,0,0,11);Flush();
	assert(Damage(1,0xB03,0)==72&&Damage(2,0xB03,1)==72);
	for(unsigned i=0;i<6;++i){now+=200;Inject(ra,rb,175,0,35,-1,0,0,10);Flush();}
	assert(Damage(1,0xB03,0)==72&&Damage(2,0xB03,1)==72);
	now+=800;Inject(ra,rb,175,0,35,-1,0,0,10);Flush();assert(spawns==2);
	Bumpers::Reset();At(a,ra,0,0,0);At(b,rb,350,0,3.14159265f);
	Inject(ra,rb,175,0,35,-1,0,0,10,0,0);Flush();
	assert(Damage(1,0xB03,0)==60&&Damage(2,0xB03,0)==60);
	Bumpers::Reset();b.ref.profile=0xB10;At(a,ra,0,0,0);At(b,rb,354.9f,31.8f,3.14159265f);
	//recorded nose impact: localA 170.1/-62.2/119.3, localB 184.8/94.0/119.4
	rb.motion.motionState.transform.translation.z=-.1f/7;
	unsigned detached=spawns;
	Inject(ra,rb,170.1f,-62.2f,119.3f,-1,0,0,18.66f);Flush();
	assert(spawns==detached+2);
	b.ref.profile=0xB03;
	Bumpers::Reset();At(a,ra,0,0,0);At(b,rb,350,0,3.14159265f);
	rb.motion.motionState.transform.translation.z=90.f/7;
	Inject(ra,rb,175,0,119,-1,0,0,18.66f);Flush();
	assert(!Bumpers::Find(1,0xB03));
	Bumpers::Reset();At(a,ra,0,0,0);At(b,rb,350,0,3.14159265f);
	Inject(ra,rb,175,0,119,-1,0,0,18.66f);
	At(b,rb,900,0,0);Flush();assert(Damage(1,0xB03,0)==100);
	Bumpers::Reset();At(a,ra,0,0,0);At(b,rb,175,80,1.5707963f);
	Inject(ra,rb,175,0,35,-1,0,0,10);Flush();
	assert(Damage(1,0xB03,0)==60&&!Bumpers::Find(2,0xB03));
	Bumpers::Reset();At(a,ra,66000,117000,1.5707963f);At(b,rb,66000,117400,1.5707963f);
	Inject(ra,rb,66000,117175,35,0,-1,0,10);
	//the struck parked car has moved before the drain, captured local contact still selects its rear
	At(b,rb,66100,117500,2.0f);Flush();
	assert(Damage(1,0xB03,0)==60&&Damage(2,0xB03,1)==60);
	Bumpers::Reset();At(a,ra,0,0,0,2);At(b,rb,800,0,0,2);
	Inject(ra,rb,350,0,70,-1,0,0,10);Flush();
	assert(Damage(1,0xB03,0)==60&&Damage(2,0xB03,1)==60);
	Bumpers::Reset();At(a,ra,0,0,0);At(b,rb,400,0,0);
	for(auto invalid:{0,1,2,3,4}){
		if(invalid==0)Inject(ra,rb,175,0,35,-1,0,0,10,8);
		if(invalid==1)Inject(ra,rb,175,0,35,-1,0,0,-10);
		if(invalid==2)Inject(ra,rb,175,0,35,0,0,1,10);
		if(invalid==3)Inject(ra,rb,0,80,35,0,1,0,10);
		if(invalid==4)Inject(ra,rb,175,0,140,-1,0,0,10);
	}
	Flush();assert(!Bumpers::Find(1,0xB03)&&!Bumpers::Find(2,0xB03));
	Inject(ra,rb,175,0,35,-1,0,0,10);rb.pWorld=nullptr;Flush();rb.pWorld=(void*)1;
	assert(!Bumpers::Find(1,0xB03));
	Inject(ra,rb,175,0,119,-1,0,0,18.66f);
	hkpShape replacement;rb.cdBody.shape=&replacement;Flush();rb.cdBody.shape=&rb.shape;
	assert(!Bumpers::Find(1,0xB03));
	Inject(ra,rb,175,0,35,-1,0,0,10);Bumpers::Repair(&b.ref);Flush();assert(!Bumpers::Find(1,0xB03));
	Inject(ra,rb,175,0,35,-1,0,0,10);now+=501;Flush();assert(!Bumpers::Find(1,0xB03));
	Inject(ra,rb,175,0,35,-1,0,0,10);Reset();Flush();assert(!Bumpers::Find(1,0xB03));
	At(a,ra,0,0,0);At(b,rb,400,0,0);
	Inject(ra,rb,175,0,35,-1,0,0,10);b.ref.disabled=true;Flush();b.ref.disabled=false;
	assert(!Bumpers::Find(1,0xB03));
	Inject(ra,rb,175,0,35,-1,0,0,10);onUpdate=ResetDuringCallback;Flush();onUpdate=nullptr;
	assert(!Bumpers::Find(2,0xB03));
	Bumpers::Reset();At(a,ra,0,0,0);At(b,rb,0,250,-1.5707963f);
	memset(doorHits,0,sizeof(doorHits));
	Inject(ra,rb,0,80,60,0,-1,0,5);Flush();assert(doorHits[1][0]==0);
	for(unsigned i=0;i<4;++i)Inject(ra,rb,float(i),80,60,0,-1,0,7);
	Inject(rb,ra,0,80,60,0,1,0,7);Flush();
	assert(fabsf(doorHits[1][0]-24)<.001f&&doorHits[1][1]==0&&doorHits[2][0]==0&&doorHits[2][1]==0);
	//the t-boning car takes front bumper damage; the struck car takes only left door damage
	assert(fabsf(Damage(2,0xB03,0)-24)<.001f&&!Bumpers::Find(1,0xB03));
	now+=10;Inject(ra,rb,0,80,60,0,-1,0,10);Flush();assert(doorHits[1][0]==60);
	now+=800;Inject(ra,rb,0,80,60,0,-1,0,7);Flush();assert(fabsf(doorHits[1][0]-84)<.001f);
	Bumpers::Reset();At(a,ra,0,0,0);At(b,rb,0,-250,1.5707963f);
	Inject(ra,rb,0,-80,60,0,1,0,10);Flush();assert(doorHits[1][1]==60);
	Bumpers::Reset();At(a,ra,0,0,0);At(b,rb,0,250,-1.5707963f);
	Inject(ra,rb,0,80,60,0,-1,0,10);Reset();Flush();assert(fabsf(doorHits[1][0]-84)<.001f);
	At(a,ra,0,0,0);At(b,rb,0,250,-1.5707963f);
	Inject(ra,rb,0,80,60,0,-1,0,10);Bumpers::Repair(&a.ref);Flush();assert(fabsf(doorHits[1][0]-84)<.001f);
	//recorded rear corner and closing speed, with an unprofiled buggy as the other participant
	Bumpers::Reset();b.ref.profile=0xADB;At(a,ra,0,0,0);At(b,rb,-413.3f,-74.7f,0);
	memset(bootHits,0,sizeof(bootHits));
	for(unsigned i=0;i<4;++i)Inject(ra,rb,-237.3f,-74.5f,33.7f,1,0,0,22.66f);
	Inject(rb,ra,-237.3f,-74.5f,33.7f,-1,0,0,22.66f);Flush();
	assert(bootHits[1]>118&&bootHits[1]<120&&bootHits[2]==0);
	assert(Damage(1,0xB03,1)==90&&Damage(1,0xB03,0)==0);
	float cornerDamage=bootHits[1];
	now+=800;Inject(ra,rb,-237.3f,-74.5f,33.7f,1,0,0,22.66f);Flush();
	assert(fabsf(bootHits[1]-2*cornerDamage)<.001f&&Damage(1,0xB03,1)==90);
	Bumpers::Reset();At(a,ra,0,0,0);At(b,rb,-413.3f,-74.7f,0);
	memset(bootHits,0,sizeof(bootHits));
	Inject(ra,rb,-237.3f,-74.5f,33.7f,1,0,0,10);Flush();
	assert(bootHits[1]>0&&bootHits[1]<60);
	//a moving manifold point raises the same episode's weighted peak, not a second full hit
	Inject(ra,rb,-237.3f,0,33.7f,1,0,0,10);Flush();
	assert(fabsf(bootHits[1]-60)<.001f);
	Inject(ra,rb,-237.3f,-74.5f,33.7f,1,0,0,10);Flush();
	assert(fabsf(bootHits[1]-60)<.001f);
	//worker publication races main-thread invalidation, with no engine pointers dereferenced by the mailbox
	BumperContact::Mailbox mail;std::atomic<bool> stop{false};
	BumperContact::Binding binding;binding.refID=7;binding.body=100;binding.world=1;mail.Bind(binding);
	std::thread worker([&]{while(!stop.load()){
		BumperContact::Contact c;c.body[0]=100;c.body[1]=200;
		if(mail.Snapshot(100,200,c.vehicle)){
			mail.Push(c);
			BumperContact::Owners owners;owners.body[0]=100;owners.body[1]=200;
			owners.vehicle[0]=c.vehicle[0];owners.refID[1]=0x01001BE6;
			mail.PushOwners(owners);
		}
	}});
	for(unsigned i=0;i<5000;++i){
		mail.Forget(7);mail.Bind(binding);
		BumperContact::Contact contacts[BumperContact::kPending];mail.Drain(contacts);
		BumperContact::Owners owners[BumperContact::kPending];unsigned count=mail.DrainOwners(owners);
		for(unsigned j=0;j<count;++j)assert(owners[j].refID[1]==0x01001BE6);
	}
	stop=true;worker.join();mail.Reset();
	BumperContact::Episodes episodes;BumperContact::Contact c;c.body[0]=100;c.body[1]=200;
	c.tick=1000;assert(episodes.Delta(c,0,0,60)==60);
	c.tick=990;assert(episodes.Delta(c,0,0,60)==0);
	c.tick=1700;assert(episodes.Delta(c,0,0,70)==10);
	c.tick=2500;assert(episodes.Delta(c,0,0,70)==70);
	episodes.Reset();c.tick=0xFFFFFFF0;assert(episodes.Delta(c,0,0,60)==60);
	c.tick=10;assert(episodes.Delta(c,0,0,60)==0);
	puts("bumper contacts PASS: recorded high nose, height separation, captured overlap, shape replacement, rear-end, head-on, parked displacement, T-bone, scale, TOI, gentle/rejected/vertical/miss, manifold peak, repeat impacts, stale/reset/reentry, threaded mailbox");
	return 0;
}
#endif
