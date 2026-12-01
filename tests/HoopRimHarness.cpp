#include "../dynamics/HoopRim.h"
#include <cassert>
#include <cstdio>

using namespace HoopRim;

struct Pass { Vec velocity; float push = 0; };

//the airframe's points carried through a ring along x, offset sideways, no rotation
static Pass Through(float offset,float speed,float rate)
{
	Ring ring{{0,0,0},{1,0,0},1};
	Vec reach[kPoints];
	unsigned points=Points(PlaneSpec::kBiplane,reach);
	Vec position{-30,offset,0},velocity{speed,0,0};
	bool inside=Inside(ring,position);
	Pass out;
	float dt=1/rate;
	for (int i=0;i<int(60*rate/speed)+1;++i) {
		Vec accel{};
		for (unsigned k=0;k<points;++k) {
			Vec push;
			if (Push(ring,inside,Add(position,Scale(reach[k],1/70.0f)),velocity,push)) {
				accel=Add(accel,push);out.push=(std::max)(out.push,Length(push));
			}
		}
		velocity=Add(velocity,Scale(accel,dt));
		position=Add(position,Scale(velocity,dt));
	}
	out.velocity=velocity;
	return out;
}

int main()
{
	Vec reach[kPoints];
	unsigned points=Points(PlaneSpec::kBiplane,reach);
	assert(points==kPoints);
	std::printf("biplane half span %.1f m\n",reach[0].y/70);
	for (float rate:{30.0f,60.0f,144.0f}) {
		Pass clean=Through(0,50,rate);
		assert(clean.push==0&&std::fabs(clean.velocity.x-50)<1e-3f);
		//centre inside, a wingtip reaching the rails: pushed back toward the middle
		Pass in=Through(13.5f,50,rate);
		std::printf("%.0f fps clip inside: push %.0f, sideways %+.2f m/s, speed %.1f\n",rate,in.push,in.velocity.y,Length(in.velocity));
		assert(in.push>0&&in.velocity.y<0&&in.velocity.x>45&&in.velocity.x<=50);
		//centre outside, a wingtip reaching in: pushed back out
		Pass out=Through(19.5f,50,rate);
		std::printf("%.0f fps clip outside: push %.0f, sideways %+.2f m/s, speed %.1f\n",rate,out.push,out.velocity.y,Length(out.velocity));
		assert(out.push>0&&out.velocity.y>0&&out.velocity.x>45);
		Pass wide=Through(25,50,rate);
		assert(wide.push==0);
	}
	{
		Ring rings[]={{{100,0,0},{1,0,0},1},{{-50,0,0},{1,0,0},1},{{60,60,0},{1,0,0},1}};
		float lead=Lead(rings,3,{0,0,0},{1,0,0});
		std::printf("lead to the hoop ahead %.1f m\n",lead);
		assert(std::fabs(lead-100)<1e-3f);
		assert(Lead(rings+1,2,{0,0,0},{1,0,0})==kLead);
		assert(Lead(rings,3,{0,0,0},{0,1,0})==kLead);
		Ring bad{{0,0,0},{0,0,0},1};
		Vec push;
		assert(!Push(bad,true,{0,15,0},{50,0,0},push)&&Length(push)==0);
		assert(!Push(rings[0],true,{0,15,0},{std::nanf(""),0,0},push));
	}
	std::printf("hoop rim ok\n");
}
