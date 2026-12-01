#include "../dynamics/TrackClimb.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace TrackClimb;
static void Check(bool ok,const char* reason)
{
	if (!ok) { std::fprintf(stderr,"FAIL: %s\n",reason); std::exit(1); }
}
static void CheckArc(const Vector* loop,unsigned count)
{
	for (int direction:{-1,1}) {
		Sample arc[kSamples];
		unsigned used=Arc(loop,count,direction,arc);
		Check(used==kSamples,"leading track arc covers the lower and upper nose in either direction");
		for (unsigned i=0;i<used;++i) {
			Check(arc[i].tangent.z>0 && direction*arc[i].outward.x>0,"leading belt moves up and probes outwards");
			Check(std::fabs(Dot(arc[i].tangent,arc[i].outward))<.00001f,"probe is perpendicular to belt");
			Check(std::fabs(Dot(arc[i].tangent,arc[i].tangent)-1)<.00001f,"belt tangent has unit length");
			Check(std::fabs(Dot(arc[i].outward,arc[i].outward)-1)<.00001f,"probe direction has unit length");
		}
		Check(arc[used-1].outward.z>0,"upper nose remains covered above the return curve");
		std::printf("arc dir %d count %u endpoints %.1f/%.1f to %.1f/%.1f\n",direction,used,arc[0].point.x,arc[0].point.z,arc[used-1].point.x,arc[used-1].point.z);
	}
}
int main(int argc,char** argv)
{
	Vector loop[]={{-100,0,0},{100,0,0},{130,0,30},{140,0,60},{130,0,90},
		{100,0,100},{-100,0,100},{-130,0,90},{-140,0,60},{-130,0,30}};
	CheckArc(loop,sizeof(loop)/sizeof(*loop));
	for (int arg=1;arg<argc;++arg) {
		FILE* file=std::fopen(argv[arg],"r"); Check(file!=nullptr,"track fixture opens");
		Vector measured[64]; unsigned count=0;
		while (count<64 && std::fscanf(file,"%f%f%f",&measured[count].x,&measured[count].y,&measured[count].z)==3) ++count;
		std::fclose(file); Check(count>=3 && count<64,"measured loop is complete"); CheckArc(measured,count);
	}
	Sample arc[kSamples];
	Check(!Arc(loop,2,1,arc) && !Arc(loop,10,0,arc),"invalid loop or direction rejects");
	for (float scale:{.5f,1.f,2.f}) {
		Vector scaled[10],reversed[10];
		for (unsigned i=0;i<10;++i) {
			scaled[i]=Add({1000,-500,200},loop[i],scale);
			reversed[9-i]=scaled[i];
		}
		for (int direction:{-1,1}) {
			Sample original[kSamples],translated[kSamples],backwards[kSamples];
			Check(Arc(loop,10,direction,original)==kSamples && Arc(scaled,10,direction,translated)==kSamples
				&& Arc(reversed,10,direction,backwards)==kSamples,"scale and winding preserve coverage");
			for (unsigned i=0;i<kSamples;++i) {
				Vector expected=Add({1000,-500,200},original[i].point,scale);
				Vector error=Add(translated[i].point,expected,-1),windingError=Add(backwards[i].point,translated[i].point,-1);
				Check(Dot(error,error)<.00001f && Dot(windingError,windingError)<.00001f,"probe points follow translated/scaled track geometry");
				Check(translated[i].tangent.z>0 && backwards[i].tangent.z>0
					&& translated[i].outward.x*direction>0 && backwards[i].outward.x*direction>0,"belt direction survives reversed loop ordering");
			}
		}
	}
	Vector rectangle[]={{-100,0,0},{100,0,0},{100,0,100},{-100,0,100}};
	for (int direction:{-1,1}) {
		Check(Arc(rectangle,4,direction,arc)==kSamples,"flat vertical nose is sampled");
		for (const auto& sample:arc)
			Check(sample.point.x==direction*100 && sample.tangent.z==1 && sample.outward.x==direction,"vertical nose selects requested leading end");
	}
	Vector flat[]={{-100,0,0},{100,0,0},{0,0,0}};
	Check(!Arc(flat,3,1,arc),"zero-height track has no entry arc");
	loop[0].z=std::numeric_limits<float>::quiet_NaN(); Check(!Arc(loop,10,1,arc),"invalid geometry rejects");
	std::puts("PASS: forward/reverse track arcs, scale/translation/winding, vertical noses and invalid geometry");
}
