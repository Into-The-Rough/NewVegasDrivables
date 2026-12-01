#include <cassert>
#include <limits>
#include <cstdio>
#include <initializer_list>
#include "../drivables/DoorCrash.h"
#include "../drivables/DoorDamage.h"
#include "../drivables/BumperDamage.h"

int main()
{
	using namespace Drivables;
	float point[3] = {0,80,60}, normal[3] = {0,1,0};
	assert(DoorCrash::Side(0xB03,point,normal)==0);
	for(unsigned other : {0xB10u,0xADFu,0xAF3u,0xAFBu,0xAFEu,0xB17u,0u})
		assert(DoorCrash::Side(other,point,normal)==-1);
	point[1]=-80;normal[1]=-1;assert(DoorCrash::Side(0xB03,point,normal)==1);
	point[1]=80;assert(DoorCrash::Side(0xB03,point,normal)==-1);
	normal[1]=1;
	for(float x : {-220.f,-100.f,90.f,175.f}) {point[0]=x;assert(DoorCrash::Side(0xB03,point,normal)==-1);}
	point[0]=0;normal[1]=0;normal[0]=1;assert(DoorCrash::Side(0xB03,point,normal)==-1);
	normal[0]=0;normal[2]=1;assert(DoorCrash::Side(0xB03,point,normal)==-1);
	normal[2]=0;normal[1]=1;
	BumperContact::Overlap overlap{{-40,70,30},{40,250,140},{22,122},true};
	point[2]=125;assert(DoorCrash::Side(0xB03,point,normal,&overlap)==0);
	assert(DoorCrash::Side(0xB03,point,normal)==-1);
	overlap.minimum[2]=140;assert(DoorCrash::Side(0xB03,point,normal,&overlap)==-1);
	overlap.minimum[2]=30;point[2]=0;assert(DoorCrash::Side(0xB03,point,normal,&overlap)==-1);
	point[2]=60;
	for(unsigned i=0;i<3;++i) {
		float old=point[i];point[i]=std::numeric_limits<float>::quiet_NaN();
		assert(DoorCrash::Side(0xB03,point,normal)==-1);point[i]=old;
	}
	DoorDamage::State state;
	assert(!DoorDamage::ApplyHit(state,0,BumperDamage::CrashDamage(5),45));
	assert(!DoorDamage::ApplyHit(state,0,BumperDamage::CrashDamage(7),45));
	assert(state.damage[0]==24&&state.damage[1]==0);
	assert(DoorDamage::ApplyHit(state,0,BumperDamage::CrashDamage(7),45));
	assert(state.missingMask==DoorDamage::kLeft);
	assert(!DoorDamage::ApplyHit(state,0,100,45));
	puts("door crash PASS: highwayman only, side/door region, roofline overlap, height separation, safe floor, accumulated damage, already missing");
}
