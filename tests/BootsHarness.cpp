#define BUMPER_MESH_TEST
#include "BumpersHarness.cpp"
#define BOOTS_TEST
namespace Drivables::BumperContacts {
	TESObjectREFR* ResolveCurrent(const BumperContact::Binding& binding) {
		auto form=LookupForm(binding.refID);
		return form&&form->typeID==kFormType_TESObjectREFR?(TESObjectREFR*)form:nullptr;
	}
}
#include "../drivables/Boots.cpp"
#ifndef VEHICLE_ADDON_PARTS_LINKED
namespace Drivables::VehicleAddonParts {
const BootProfiles::Profile* FindBootProfile(unsigned form){return BootProfiles::Find(form);}
const BumperProfiles::Profile* FindBumperProfile(unsigned form){return BumperProfiles::Find(form);}
}
#endif

static void ResetBootOnUpdate(){Drivables::Boots::Update(.1f);Drivables::Boots::Reset();onUpdate=nullptr;}
static Fixture* disposableBoot=nullptr;
static void DeleteBootOnUpdate(){delete disposableBoot;disposableBoot=nullptr;onUpdate=nullptr;}

static int RunBootLifecycle(unsigned profile, const char* name)
{
	using namespace Drivables;
	using namespace Boots;
	body.motion.linVelocity={0,0,0};body.motion.angVelocity={0,0,0};
	Fixture car(1,profile);NiAVObject lid;lid.name=name;car.root.child[0]=&lid;
	BumperContact::Binding binding;binding.refID=1;
	float recorded[3]={-237.3f,-74.5f,33.7f},rearNormal[3]={-1,0,0};
	assert(BootDamage::Contact(0xB03,recorded,rearNormal));
	float recordedDamage=BootDamage::CrashDamage(0xB03,recorded,rearNormal,22.66f);
	assert(recordedDamage>BootDamage::kLatchHealth&&recordedDamage<BumperDamage::CrashDamage(22.66f));
	Hit(binding,recordedDamage);Update(.1f);
	assert(Find(1)->damage==BootDamage::kLatchHealth&&Find(1)->angle>0);
	Repair(&car.ref);
	float p[3]={-238,0,40},n[3]={-1,0,0};
	assert(BootDamage::Contact(0xB03,p,n));
	assert(!BootDamage::Contact(0xB10,p,n));
	p[0]=175;n[0]=1;assert(!BootDamage::Contact(0xB03,p,n));
	p[0]=0;p[1]=80;n[0]=0;n[1]=1;assert(!BootDamage::Contact(0xB03,p,n));
	p[0]=-238;p[1]=0;n[1]=0;n[2]=1;assert(!BootDamage::Contact(0xB03,p,n));
	Hit(binding,BumperDamage::CrashDamage(5));assert(!Find(1));
	Hit(binding,24);Update(.1f);assert(Find(1)->angle==0&&Find(1)->damage==24);
	Hit(binding,36);Update(1.f/60);float first=Find(1)->angle;
	assert(first>0&&first<BootDamage::kOpenAngle*.2f);
	assert(lid.LocalRotate().cr[0][2]>0&&lid.LocalRotate().cr[2][0]<0);
	for(unsigned i=0;i<100;++i)Update(1.f/60);
	assert(Find(1)->angle==BootDamage::kOpenAngle);
	unsigned previous=updates;Update(.1f);Apply(&car.ref);assert(updates==previous);
	NVSESerializationInterface ser;Save(&ser);assert(ser.type=='DRVK');
	Reset();Update(.1f);assert(!Find(1)&&lid.LocalRotate().cr[0][2]==0);
	Load(&ser,2,ser.bytes.size());Apply(&car.ref);assert(Find(1)->angle==BootDamage::kOpenAngle);
	NiAVObject replacement;replacement.name=name;car.root.child[0]=&replacement;
	Apply(&car.ref);assert(replacement.LocalRotate().cr[0][2]>0);
	Repair(&car.ref);assert(!Find(1)&&replacement.LocalRotate().cr[0][2]==0);
	config.hoodDamage=false;Hit(binding,100);assert(!Find(1));config.hoodDamage=true;
	car.ref.health=0;Hit(binding,100);assert(!Find(1));car.ref.health=1000;
	Hit(binding,100);onUpdate=ResetBootOnUpdate;Update(.1f);assert(!Find(1));
	Update(.1f);assert(replacement.LocalRotate().cr[0][2]==0);
	ser.cursor=0;Load(&ser,3,ser.bytes.size());assert(!Find(1));
	ser.cursor=0;Load(&ser,1,ser.bytes.size()-1);assert(!Find(1));
	Hit(binding,std::numeric_limits<float>::quiet_NaN());assert(!Find(1));
	NVSESerializationInterface old;
	old.WriteRecord32(1);old.WriteRecord32(1);float damage=60;old.WriteRecordData(&damage,4);
	Load(&old,1,old.bytes.size());assert(Find(1)->damage==60&&!Find(1)->gone&&Find(1)->hinge==0);
	Repair(&car.ref);
	Hit(binding,1000);Hit(binding,1000);assert(Find(1)->damage==60&&Find(1)->hinge==0);
	for(unsigned i=0;i<50;++i)Update(.02f);
	Hit(binding,60);assert(Find(1)->hinge==60);
	unsigned before=spawns;spawnSuccess=false;Update(.02f);
	assert(spawns==before+1&&!Find(1)->gone&&!(replacement.m_flags&1));
	for(unsigned i=0;i<30;++i)Update(.02f);
	assert(spawns==before+1);
	spawnSuccess=true;
	for(unsigned i=0;i<110;++i)Update(.02f);
	assert(spawns==before+2&&Find(1)->gone&&(replacement.m_flags&1));
	assert(launch.scale==1&&launchVelocity.x<0&&launchVelocity.z>0&&launchAngular.y>0);
	Save(&ser);Reset();ser.cursor=0;Load(&ser,2,ser.bytes.size());Apply(&car.ref);
	assert(Find(1)->gone&&(replacement.m_flags&1));
	Repair(&car.ref);assert(!(replacement.m_flags&1));
	Hit(binding,60);
	body.motion.linVelocity={14*70*HavokBody::kVelScale,0,0};
	float minimum=10,maximum=0;
	for(unsigned i=0;i<100;++i){Update(.02f);if(i>50){minimum=fminf(minimum,Find(1)->angle);maximum=fmaxf(maximum,Find(1)->angle);}}
	assert(maximum-minimum>.05f&&!Find(1)->gone);
	body.motion.linVelocity={0,0,0};Update(.02f);assert(Find(1)->wind==0);
	body.motion.linVelocity={14*70*HavokBody::kVelScale,0,0};
	body.motion.type=hkpMotion::kMotionType_FixedRigid;
	for(unsigned i=0;i<200;++i)Update(.02f);
	assert(Find(1)->wind==0&&!Find(1)->gone);
	body.motion.type=2;
	for(unsigned i=0;i<180;++i)Update(.02f);
	assert(Find(1)->gone);
	assert(launchVelocity.x<body.motion.linVelocity.x&&launchVelocity.z>0);
	Repair(&car.ref);body.motion.linVelocity={0,0,0};
	Hit(binding,60);for(unsigned i=0;i<50;++i)Update(.02f);Hit(binding,60);
	onSpawn=ResetBootOnUpdate;Update(.02f);onSpawn=nullptr;
	assert(!Find(1));Update(.02f);assert(!(replacement.m_flags&1));
	disposableBoot=new Fixture(2,profile);disposableBoot->front.name=name;
	BumperContact::Binding lost;lost.refID=2;Hit(lost,60);
	for(unsigned i=0;i<50;++i)Update(.02f);
	Hit(lost,60);before=spawns;onUpdate=DeleteBootOnUpdate;Update(.02f);
	assert(!disposableBoot&&spawns==before&&Find(2)&&!Find(2)->gone);Forget(2);
	puts("boot PASS: rear contact only, gentle floor, accumulation, gradual opening, positive-y hinge, settled no-op, save/load, repair, replaced 3d, disabled/destroyed, reset/reentry, invalid records");
	return 0;
}

static int RunHandLid()
{
	using namespace Drivables;
	using namespace Boots;
	const float metre = 70 * HavokBody::kVelScale;
	body.motion.linVelocity = {0, 0, 0};
	body.motion.angVelocity = {0, 0, 0};
	body.motion.type = 2;
	Fixture car(1, 0xB03);
	NiAVObject lid;
	lid.name = "HighwaymanBoot";
	car.root.child[0] = &lid;
	Fixture bare(2, 0xAFB);
	assert(LidState(&bare.ref) == Lid::None && !SetOpen(&bare.ref, true) && !Reachable(&bare.ref));
	assert(LidState(&car.ref) == Lid::Shut && !Reachable(&car.ref) && SetOpen(&car.ref, false) && !Find(1));
	assert(SetOpen(&car.ref, true) && LidState(&car.ref) == Lid::Open && !Reachable(&car.ref));
	for (unsigned i = 0; i < 100; ++i) Update(1.f / 60);
	assert(Find(1)->angle == BootDamage::kOpenAngle && Reachable(&car.ref) && lid.LocalRotate().cr[0][2] > 0);
	unsigned ids[4];
	assert(Opened(ids, 4) == 1 && ids[0] == 1);
	NVSESerializationInterface ser;
	Save(&ser);
	Reset();
	Update(.1f);
	Load(&ser, 2, ser.bytes.size());
	assert(!Find(1) && lid.LocalRotate().cr[0][2] == 0);
	SetOpen(&car.ref, true);
	for (unsigned i = 0; i < 100; ++i) Update(1.f / 60);
	assert(SetOpen(&car.ref, false) && LidState(&car.ref) == Lid::Shut);
	Update(1.f / 60);
	assert(Find(1)->angle > 0 && Find(1)->angle < BootDamage::kOpenAngle);
	for (unsigned i = 0; i < 100; ++i) Update(1.f / 60);
	assert(!Find(1) && lid.LocalRotate().cr[0][2] == 0 && !TakeSlam());
	SetOpen(&car.ref, true);
	body.motion.linVelocity = {10 * metre, 0, 0};
	float minimum = 10, maximum = 0;
	for (unsigned i = 0; i < 100; ++i) {
		Update(.02f);
		if (i > 50) {
			minimum = fminf(minimum, Find(1)->angle);
			maximum = fmaxf(maximum, Find(1)->angle);
		}
	}
	assert(maximum - minimum > .05f && Find(1)->open);
	body.motion.linVelocity = {9.95f * metre, 0, 0};
	Update(.02f);
	assert(Find(1)->open);
	body.motion.linVelocity = {8 * metre, 0, 0};
	Update(.02f);
	assert(!Find(1)->open && TakeSlam() == 1 && !TakeSlam() && LidState(&car.ref) == Lid::Shut);
	for (unsigned i = 0; i < 100; ++i) Update(.02f);
	assert(!Find(1));
	SetOpen(&car.ref, true);
	for (unsigned i = 0; i < 20; ++i) Update(.02f);
	body.motion.linVelocity = {8 * metre, 0, metre};
	Update(.02f);
	assert(!Find(1)->open && TakeSlam() == 1);
	body.motion.linVelocity = {2 * metre, 0, 0};
	for (unsigned i = 0; i < 100; ++i) Update(.02f);
	SetOpen(&car.ref, true);
	Update(.02f);
	body.motion.linVelocity = {0, 0, 0};
	Update(.02f);
	assert(Find(1)->open);
	body.motion.linVelocity = {14 * metre, 0, 0};
	Update(.02f);
	for (unsigned i = 0; i < 70; ++i) Update(.02f);
	assert(Find(1)->open);
	for (unsigned i = 0; i < 10; ++i) Update(.02f);
	assert(!Find(1)->open && TakeSlam() == 1);
	body.motion.linVelocity = {0, 0, 0};
	for (unsigned i = 0; i < 100; ++i) Update(.02f);
	assert(!Find(1));
	BumperContact::Binding binding;
	binding.refID = 1;
	Hit(binding, 24);
	SetOpen(&car.ref, true);
	for (unsigned i = 0; i < 100; ++i) Update(.02f);
	SetOpen(&car.ref, false);
	for (unsigned i = 0; i < 100; ++i) Update(.02f);
	assert(Find(1) && Find(1)->damage == 24 && Find(1)->angle == 0);
	SetOpen(&car.ref, true);
	Hit(binding, 60);
	assert(LidState(&car.ref) == Lid::Hanging && !SetOpen(&car.ref, false) && Reachable(&car.ref));
	Repair(&car.ref);
	assert(LidState(&car.ref) == Lid::Shut && !Find(1));
	config.hoodDamage = false;
	SetOpen(&car.ref, true);
	for (unsigned i = 0; i < 100; ++i) Update(.02f);
	assert(Reachable(&car.ref) && lid.LocalRotate().cr[0][2] > 0);
	config.hoodDamage = true;
	Repair(&car.ref);
	puts("hand lid PASS: lift, reach, shut, loads shut, bounce, brake and jolt and wind slam, gentle slowing holds, damage kept, hanging lid stays up, no damage setting");
	return 0;
}

int main()
{
	using namespace Drivables;
	for (const auto& p : BootProfiles::kProfiles) RunBootLifecycle(p.profileLow,p.node);
	RunHandLid();
	Fixture highwayman(1,0xB03),rusty(2,0xAF3),corvega(3,0xAFB),missing(4,0xAF3),hotrod(5,0xADF);
	highwayman.front.name="HighwaymanBoot";rusty.front.name="OldRustyBoot";corvega.front.name="OldRustyBoot";
	hotrod.front.name="HotrodBoot";
	for (unsigned id=1;id<=5;++id) {
		BumperContact::Binding binding;binding.refID=id;Boots::Hit(binding,id==2?30:60);
	}
	assert(Boots::Find(1)->damage==60&&Boots::Find(2)->damage==30);
	assert(!Boots::Find(3)&&!Boots::Find(4));
	assert(Boots::Find(5)->damage==60);
	UInt32 ids[Boots::kCapacity];assert(Boots::CopyRefs(ids)==4);
	NVSESerializationInterface saved;Boots::Save(&saved);Boots::Reset();
	Boots::Load(&saved,2,saved.bytes.size());
	assert(Boots::Find(1)->damage==60&&Boots::Find(2)->damage==30);
	Boots::Repair(&rusty.ref);assert(!Boots::Find(2)&&Boots::Find(1)->damage==60);
	assert(Boots::Find(5)->damage==60);
	Boots::Repair(&hotrod.ref);assert(!Boots::Find(5)&&Boots::Find(1)->damage==60);
	Boots::Reset();Boots::Update(.02f);
	puts("boot fleet PASS: all lifecycles, mixed save/load, isolated repair, missing lid and Corvega rejected");
	return 0;
}
