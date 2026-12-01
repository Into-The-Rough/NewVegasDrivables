#include <cassert>
#include <cstdio>
#include <limits>
#include <initializer_list>
#include "../drivables/BootDamage.h"

int main()
{
	using namespace Drivables;
	float point[3]={-237.3f,-74.5f,33.7f},normal[3]={-1,0,0};
	auto hit=[&](float speed=22.66f) {return BootDamage::CrashDamage(0xB03,point,normal,speed);};
	float recorded=hit();
	assert(recorded>118&&recorded<120);
	assert(hit(5)==0&&hit(0)==0&&hit(-10)==0);
	assert(hit(10)>0&&hit(10)<BootDamage::kLatchHealth);
	for(unsigned side=0;side<2;++side) {
		float sign=side?-1.f:1.f;
		point[1]=sign*61;
		assert(hit(10)==60);
		float previous=hit();
		for(float distance=61.5f;distance<100;distance+=.5f) {
			point[1]=sign*distance;float damage=hit();
			assert(damage>=0&&damage<=previous);previous=damage;
		}
		assert(previous==0);
		point[1]=sign*74.5f;
		assert(hit()>BootDamage::kLatchHealth);
	}
	point[1]=0;assert(hit(10)==60);
	point[0]=175;normal[0]=1;assert(hit()==0);
	point[0]=0;point[1]=80;normal[0]=0;normal[1]=1;assert(hit()==0);
	point[0]=-237.3f;point[1]=-74.5f;normal[1]=0;normal[2]=1;assert(hit()==0);
	normal[2]=0;normal[0]=-1;point[2]=110;assert(hit()==0);
	BumperContact::Overlap overlap{{-400,-100,20},{-230,100,130},{22,122},true};
	assert(BootDamage::CrashDamage(0xB03,point,normal,22.66f,&overlap)>60);
	overlap.minimum[2]=100;assert(BootDamage::CrashDamage(0xB03,point,normal,22.66f,&overlap)==0);
	point[2]=33.7f;
	assert(BootDamage::CrashDamage(0xB10,point,normal,22.66f)==0);
	assert(BootDamage::CrashDamage(0xB03,nullptr,normal,22.66f)==0);
	assert(BootDamage::CrashDamage(0xB03,point,nullptr,22.66f)==0);
	float invalid[]={std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()};
	for(float value:invalid) {
		assert(hit(value)==0);
		for(unsigned i=0;i<3;++i) {
			float saved=point[i];point[i]=value;assert(hit()==0);point[i]=saved;
			saved=normal[i];normal[i]=value;assert(hit()==0);normal[i]=saved;
		}
	}
	printf("boot corner PASS: logged hit %.2f latch damage, centre unchanged, both corners taper, safe floor, side/front/ground/height/invalid gates\n",recorded);
	point[0]=-212;point[1]=0;point[2]=35;
	assert(BootDamage::CrashDamage(0xAF3,point,normal,10)==60);
	assert(BootDamage::CrashDamage(0xAF3,point,normal,5)==0);
	for(float side : {-1.f,1.f}) {
		float previous=60;
		for(float y=0;y<130;y+=.5f) {
			point[1]=side*y;float damage=BootDamage::CrashDamage(0xAF3,point,normal,10);
			assert(damage>=0&&damage<=previous);previous=damage;
		}
		assert(previous==0);
	}
	point[1]=0;assert(!BootDamage::Contact(0xAFB,point,normal));
	point[0]=175;normal[0]=1;assert(!BootDamage::Contact(0xAF3,point,normal));
	puts("old rusty rear contacts PASS: centre/corner/floor, front and unsupported Corvega rejected");
	point[0]=-108;point[1]=0;point[2]=43;normal[0]=-1;
	assert(BootDamage::CrashDamage(0xADF,point,normal,10)==60);
	assert(BootDamage::CrashDamage(0xADF,point,normal,5)==0);
	for(float side : {-1.f,1.f}) {
		float previous=60;
		for(float y=0;y<90;y+=.5f) {
			point[1]=side*y;float damage=BootDamage::CrashDamage(0xADF,point,normal,10);
			assert(damage>=0&&damage<=previous);previous=damage;
		}
		assert(previous==0);
	}
	point[0]=126;point[1]=0;point[2]=24;normal[0]=1;
	assert(!BootDamage::Contact(0xADF,point,normal));
	puts("hotrod rear contacts PASS: actual compact bumper bounds, centre/corner/floor, front rejected");
}
