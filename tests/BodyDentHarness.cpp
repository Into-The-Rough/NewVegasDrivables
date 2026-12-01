#include "../dynamics/BodyDent.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <tuple>
#include <vector>

using namespace BodyDent;
static void Check(bool passed, const char* reason) {
	if (!passed) { std::fprintf(stderr,"FAIL: %s\n",reason); std::exit(1); }
}

int main(int argc, char** argv)
{
	Check(argc == 2,"pass patrol-body.bin");
	std::ifstream file(argv[1],std::ios::binary);
	uint32_t count=0, faces=0;
	Vector bound;
	float radius=0;
	file.read((char*)&count,4); file.read((char*)&faces,4);
	file.read((char*)&bound,sizeof(bound)); file.read((char*)&radius,4);
	Check(count == 10824 && faces == 6369,"current Patrol mesh counts");
	std::vector<Vector> rest(count), normals(count), binormals(count), tangents(count), dent(count);
	for (auto* v : {&rest,&normals,&binormals,&tangents}) file.read((char*)v->data(),count*sizeof(Vector));
	std::vector<uint16_t> triangles(faces*3);
	file.read((char*)triangles.data(),triangles.size()*sizeof(uint16_t));
	Check(bool(file),"complete mesh input");
	unsigned moved=0, frameFailures=0;
	float peak=0, minDet=1;
	std::map<std::tuple<float,float,float>,Vector> seams;
	for (unsigned i=0;i<count;++i) {
		Vector p=rest[i];
		auto sample=Evaluate(p,1);
		dent[i]=sample.position;
		Check(Finite(sample.position),"finite deformed positions");
		Vector delta=Add(dent[i],p,-1), fromBound=Add(dent[i],bound,-1);
		Check(Dot(fromBound,fromBound) <= radius*radius*1.00001f,"original conservative bound retained");
		float distance=std::sqrt(Dot(delta,delta));
		if (distance > .001f) ++moved;
		peak=std::max(peak,distance); minDet=std::min(minDet,sample.determinant);
		Check(Dot(delta,kDirection) >= -.00001f,"displacement stays inward");
		Vector intact=Evaluate(p,0).position;
		Check(intact.x==p.x && intact.y==p.y && intact.z==p.z,"zero restores exact rest positions");
		auto key=std::make_tuple(p.x,p.y,p.z);
		auto [found,inserted]=seams.emplace(key,dent[i]);
		if (!inserted) Check(Dot(Add(found->second,dent[i],-1),Add(found->second,dent[i],-1))==0,"exact positional seams remain joined");
		if (Dot(sample.gradient,sample.gradient)>0) {
			Vector n=normals[i], b=binormals[i], t=tangents[i];
			if (!Frame(sample,n,b,t)) { ++frameFailures; continue; }
			Check(std::fabs(Dot(n,b))<.0001f && std::fabs(Dot(n,t))<.0001f && std::fabs(Dot(b,t))<.0001f,"orthonormal transported shading frame");
			Check(Dot(Cross(b,t),n)*Dot(Cross(binormals[i],tangents[i]),normals[i])>0,"authored frame handedness retained");
		}
	}
	Check(moved>100 && moved<count/3 && peak>5,"localized visible dent");
	Check(frameFailures==0,"valid authored frames in dent region");
	for (unsigned i=0;i<faces;++i) {
		auto a=triangles[i*3],b=triangles[i*3+1],c=triangles[i*3+2];
		Check(a<count && b<count && c<count,"triangle indices");
		Check(PreservesFace(rest[a],rest[b],rest[c],dent[a],dent[b],dent[c]),"triangle orientation and area retained");
	}
	Vector probe=Add(kCenter,{.3f,.2f,.1f},30), n={1,0,0}, b={0,1,0}, t={0,0,1};
	auto sample=Evaluate(probe,1);
	Check(Frame(sample,n,b,t),"sample shading frame");
	float h=.02f;
	Vector dy=Add(Evaluate(Add(probe,{0,1,0},h),1).position,Evaluate(Add(probe,{0,1,0},-h),1).position,-1);
	Vector dz=Add(Evaluate(Add(probe,{0,0,1},h),1).position,Evaluate(Add(probe,{0,0,1},-h),1).position,-1);
	Check(std::fabs(Dot(n,dz))<.00001f && std::fabs(Dot(n,dy))<.00001f,"transported normal agrees with independent surface differences");
	for (Vector direction : {Vector{1,0,0},Vector{0,-1,0},Vector{-.6f,-.8f,0}}) {
		Field f{kCenter,kRadius,direction,18};
		Vector normal={.6f,.8f,0}, across={-.8f,.6f,0}, up={0,0,1}, binormal=across, tangent=up;
		Check(Frame(Evaluate(probe,f),normal,binormal,tangent),"variable-direction frame");
		Vector a=Add(Evaluate(Add(probe,across,h),f).position,Evaluate(Add(probe,across,-h),f).position,-1);
		Vector b=Add(Evaluate(Add(probe,up,h),f).position,Evaluate(Add(probe,up,-h),f).position,-1);
		Check(Normalize(a) && Normalize(b) && std::fabs(Dot(normal,a))<.001f && std::fabs(Dot(normal,b))<.001f,
			"variable direction normal agrees with surface differences");
	}
	for (unsigned i : {1438u,1767u}) {
		Vector normal=normals[i], binormal=binormals[i], tangent=tangents[i];
		Check(Dot(binormal,binormal)==0 && Dot(tangent,tangent)==0,"authored zero tangent pair fixture");
		Field f{Add(rest[i],{5,-15,5},1),{42,42,42},{0,1,0},8};
		Check(Frame(Evaluate(rest[i],f),normal,binormal,tangent),"zero pair does not reject a body dent");
		Check(Finite(normal) && std::fabs(Dot(normal,normal)-1)<.0001f
			&& Dot(binormal,binormal)==0 && Dot(tangent,tangent)==0,"valid transported normal with original absent tangents");
	}
	for (Vector authoredTangent : {Vector{0,-1,0},Vector{0,0,0},Vector{1,0,0}}) {
		Vector normal={1,0,0}, binormal={0,-1,0}, tangent=authoredTangent;
		Field f{{0,0,0},{42,42,42},{-.8f,-.6f,0},6};
		Check(Frame(Evaluate({8,9,10},f),normal,binormal,tangent),"finite singular authored frames survive transport");
		Check(Finite(normal) && Finite(binormal) && Finite(tangent),"singular frame stays finite");
		if(Dot(authoredTangent,authoredTangent)==0)Check(Dot(tangent,tangent)==0,"missing tangent stays absent");
	}
	{
		Vector normal={1,-.00000550072f,.0001539214f}, binormal={1,0,0}, tangent={0,.0001539214f,.00000550072f};
		Field f{{0,0,0},{42,42,42},{-.8f,-.6f,0},6};
		Check(Frame(Evaluate({8,9,10},f),normal,binormal,tangent),"type 736 authored frame keeps its non-tangent binormal");
	}
	std::printf("PASS: %u vertices, %u faces; moved %u; peak %.3f gu; min determinant %.3f; seams, winding, bounds and shading valid\n",count,faces,moved,peak,minDet);
}
