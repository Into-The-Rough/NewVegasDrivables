#define REAR_LIGHT_CONTACT_TEST
#include "BumperContactsHarness.cpp"

struct RearContactFixture : Fixture {
	NiAVObject lamps[4];
	RearContactFixture(unsigned id,unsigned profile):Fixture(id,profile) {
		const char* names[]={"RearLampBrakeGlowL","RearLampDead0Brake","RearLampBrakeGlowR","RearLampDead1Brake"};
		for(unsigned i=0;i<4;++i){lamps[i].name=names[i];lamps[i].m_flags=i%2;root.child[i]=&lamps[i];}
	}
};
static void ResetRearContact(){RearLights::Reset();BumperContacts::Reset();onUpdate=nullptr;}

int main()
{
	BumperContacts::s_live=true;s_hkImpScale=2;
	unsigned cases=0;
	for(const auto& profile:RearLightProfiles::kProfiles)
		for(float yaw:{0.f,.7f,1.57f,3.14f}) for(float scale:{.7f,1.f,1.3f})
			for(unsigned side=0;side<profile.count;++side) {
				RearContactFixture car(1,profile.profileLow);hkpRigidBody body,wall;
				BumperContacts::Reset();RearLights::Reset();Bumpers::Reset();
				At(car,body,66000,117000,yaw,scale);
				const auto& p=profile.parts[side];float local[3];
				for(unsigned i=0;i<3;++i)local[i]=(p.minimum[i]+p.maximum[i])*.5f;
				float c=cosf(yaw),s=sinf(yaw);
				float x=66000+scale*(c*local[0]-s*local[1]),y=117000+scale*(s*local[0]+c*local[1]),z=scale*local[2];
				Inject(body,wall,x,y,z,c,s,0,6.99f);Flush();assert(!RearLights::Mask(1));
				Inject(body,wall,x,y,z,-c,-s,0,12);Flush();assert(!RearLights::Mask(1));
				Inject(body,wall,x,y,z,0,0,1,12);Flush();assert(!RearLights::Mask(1));
				Inject(body,wall,x,y,z,c,s,0,12,8);Flush();assert(!RearLights::Mask(1));
				Inject(body,wall,x,y,z,c,s,0,12);
				//parked hull motion after the contact cannot change the captured local lamp region
				At(car,body,66100,117050,yaw+.2f,scale);
				Flush();assert(RearLights::Mask(1)==(1u<<side));
				assert(car.lamps[side*2].m_flags&1);assert(!(car.lamps[side*2+1].m_flags&1));
				RearLights::Repair(&car.ref);assert(!RearLights::Mask(1));++cases;
			}
	RearContactFixture rear(1,0xB03),nose(2,0xB03);hkpRigidBody a,b;
	for(unsigned mode=0;mode<5;++mode) {
		BumperContacts::Reset();Bumpers::Reset();RearLights::Reset();RearLights::Update();
		At(rear,a,0,0,0);At(nose,b,-430,0,0);
		if(mode==1){b.shape.minimum[1]=55.f/7;b.shape.maximum[1]=75.f/7;}
		if(mode==2){b.shape.minimum[2]=200.f/7;b.shape.maximum[2]=300.f/7;}
		Inject(a,b,-242,0,35,1,0,0,12);
		if(mode==3)BumperContacts::Forget(1);
		if(mode==4)onUpdate=ResetRearContact;
		Flush();onUpdate=nullptr;
		assert(RearLights::Mask(1)==(mode==0?3u:mode==1?1u:0u));
		assert(!RearLights::Mask(2));
	}
	printf("rear light contacts PASS: %u fleet rear/corner impacts, native mailbox, yaw/scale/parked displacement, front/ground/gentle rejection, physical overlap, opposite nose, stale/reentrant reset\n",cases);
}
