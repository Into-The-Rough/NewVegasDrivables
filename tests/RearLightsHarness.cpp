#define BUMPER_MESH_TEST
#include "BumpersHarness.cpp"
#define REAR_LIGHTS_TEST
static unsigned lampSounds=0;
namespace Drivables {static void PlayVehicleSound(const char*,float=1){++lampSounds;}}
#include "../drivables/RearLights.cpp"
#include "../drivables/RearLightDamage.h"

struct LampFixture : Fixture {
	NiAVObject lamps[8];
	NiAVObject parents[2];
	LampFixture(unsigned id,unsigned profile):Fixture(id,profile) {
		for(unsigned layer=0;layer<2;++layer) {
			parents[layer].name=VehicleAddonParts::RearLampParent(profile,0,layer);
			parents[layer].m_flags=15;root.child[8+layer]=&parents[layer];
		}
		for(unsigned side=0;side<2;++side) for(unsigned kind=0;kind<2;++kind) for(unsigned dead=0;dead<2;++dead) {
			unsigned index=side*4+kind*2+dead;
			lamps[index].name=VehicleAddonParts::RearLampNode(profile,side,kind,dead != 0);
			lamps[index].m_flags=dead?15:14;root.child[index]=&lamps[index];
		}
	}
};
static LampFixture* disposableLamp=nullptr;
static void DeleteLamp(){delete disposableLamp;disposableLamp=nullptr;onUpdate=nullptr;}
static void ResetLamp(){RearLights::Reset();onUpdate=nullptr;}
static void RepairLamp(){RearLights::Repair((TESObjectREFR*)LookupForm(1));onUpdate=nullptr;}

#ifndef REAR_LIGHT_MESH_TEST
int main()
{
	using namespace RearLights;
	for(const auto& p:RearLightProfiles::kProfiles) {
		LampFixture f(1,p.profileLow);
		unsigned all=(1u<<p.count)-1;
		Apply(&f.ref);unsigned before=updates;Apply(&f.ref);assert(updates==before);
		assert(SetLampState(&f.ref,RearLampPolicy::kBrake));
		assert(!(f.parents[0].m_flags&1)&&(f.parents[1].m_flags&1));
		before=updates;assert(SetLampState(&f.ref,RearLampPolicy::kBrake));assert(updates==before);
		assert(SetLampState(&f.ref,RearLampPolicy::kReverse));
		assert((f.parents[0].m_flags&1)&&!(f.parents[1].m_flags&1));
		auto shot=CaptureCrash(&f.ref,1);assert(shot.refID==1&&shot.mask==1);
		ApplyShot(shot);assert(Mask(1)==1);
		assert((f.lamps[0].m_flags&1)&&!(f.lamps[1].m_flags&1));
		assert((f.lamps[2].m_flags&1)&&!(f.lamps[3].m_flags&1));
		assert(SetLampState(&f.ref,RearLampPolicy::kBrake|RearLampPolicy::kReverse));
		assert(!(f.parents[0].m_flags&1)&&!(f.parents[1].m_flags&1));
		assert((f.lamps[0].m_flags&1)&&!(f.lamps[1].m_flags&1));
		assert(!(f.lamps[4].m_flags&1)&&(f.lamps[5].m_flags&1));
		before=lampSounds;ApplyShot(shot);assert(lampSounds==before);
		NVSESerializationInterface saved;Save(&saved);assert(saved.type=='DRVE'&&saved.version==1);
		Reset();Reset();Update();assert(!Mask(1)&&!(f.lamps[0].m_flags&1)&&(f.lamps[1].m_flags&1));
		Load(&saved,1,saved.bytes.size());Apply(&f.ref);assert(Mask(1)==1&&(f.lamps[0].m_flags&1));
		Repair(&f.ref);assert(!Mask(1));ApplyShot(shot);assert(!Mask(1));
		shot=CaptureCrash(&f.ref,all);config.glassShatter=false;ApplyShot(shot);assert(!Mask(1));config.glassShatter=true;
		f.ref.health=0;ApplyShot(shot);assert(!Mask(1));f.ref.health=1000;
		f.ref.disabled=true;ApplyShot(shot);assert(!Mask(1));f.ref.disabled=false;
		NiAVObject changed;f.ref.root=&changed;ApplyShot(shot);assert(!Mask(1));f.ref.root=&f.root;
		ApplyShot(shot);assert(Mask(1)==all);config.glassShatter=false;Apply(&f.ref);assert(!(f.lamps[0].m_flags&1));
		config.glassShatter=true;Apply(&f.ref);assert(f.lamps[0].m_flags&1);
		Repair(&f.ref);shot=CaptureCrash(&f.ref,1);onUpdate=ResetLamp;ApplyShot(shot);assert(!Mask(1));Update();
		shot=CaptureCrash(&f.ref,all);onUpdate=RepairLamp;ApplyShot(shot);assert(!Mask(1));Update();
		assert(!(f.lamps[0].m_flags&1)&&(f.lamps[1].m_flags&1));
		shot=CaptureCrash(&f.ref,1);shot.damage=std::numeric_limits<float>::quiet_NaN();ApplyShot(shot);assert(!Mask(1));
		disposableLamp=new LampFixture(2,p.profileLow);shot=CaptureCrash(&disposableLamp->ref,1);
		onUpdate=DeleteLamp;ApplyShot(shot);assert(!disposableLamp);Forget(2);
		disposableLamp=new LampFixture(2,p.profileLow);onUpdate=DeleteLamp;
		assert(!SetLampState(&disposableLamp->ref,RearLampPolicy::kBrake));assert(!disposableLamp);Forget(2);
		onUpdate=ResetLamp;assert(!SetLampState(&f.ref,RearLampPolicy::kOff));Update();
		for(unsigned side=0;side<p.count;++side) {
			float point[3],outward[3]={-1,0,0};
			for(unsigned a=0;a<3;++a)point[a]=(p.parts[side].minimum[a]+p.parts[side].maximum[a])*.5f;
			assert(RearLightDamage::CrashMask(p.profileLow,point,outward,7)==(1u<<side));
			assert(!RearLightDamage::CrashMask(p.profileLow,point,outward,6.99f));
			outward[0]=1;assert(!RearLightDamage::CrashMask(p.profileLow,point,outward,20));
			outward[0]=0;outward[2]=1;assert(!RearLightDamage::CrashMask(p.profileLow,point,outward,20));
		}
	}
	LampFixture a(1,0xB03),b(2,0xADF),unknown(3,0xFFFF);
	assert(!CaptureCrash(&unknown.ref,3).refID);
	ApplyShot(CaptureCrash(&a.ref,1));ApplyShot(CaptureCrash(&b.ref,2));
	NVSESerializationInterface ser;Save(&ser);Reset();Load(&ser,1,ser.bytes.size());
	assert(Mask(1)==1&&Mask(2)==2);Transfer(1,2);assert(!Mask(1)&&Mask(2)==3);
	Repair(&b.ref);assert(!Mask(2));
	ser.cursor=0;Load(&ser,2,ser.bytes.size());assert(!Mask(1));
	ser.cursor=0;Load(&ser,1,ser.bytes.size()-1);assert(!Mask(1));
	ser.bytes.clear();ser.cursor=0;ser.WriteRecord32(1);ser.WriteRecord32(1);ser.WriteRecord32(4);
	Load(&ser,1,ser.bytes.size());assert(!Mask(1));
	puts("rear lamps PASS: whole fleet, independent sides, hidden glows/dead faces, no-op and duplicate suppression, save/load, repair/transfer, stale/disabled/destroyed/reset/deletion callbacks, crash direction/speed");
}
#endif
