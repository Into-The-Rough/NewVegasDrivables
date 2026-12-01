#include "../dynamics/CarCrushMesh.h"
#include "../dynamics/CarCrushField.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>

using namespace CarCrushMesh;

static void Check(bool ok,const char* reason)
{
	if (!ok) { std::fprintf(stderr,"FAIL: %s\n",reason); std::exit(1); }
}

template<class T> static T Read(std::ifstream& file)
{
	T value;
	file.read(reinterpret_cast<char*>(&value),sizeof(value));
	Check(bool(file),"complete asset");
	return value;
}

int main(int argc,char** argv)
{
	Check(argc==2,"pass a ccrush asset");
	std::ifstream file(argv[1],std::ios::binary);
	Check(Read<std::array<char,4>>(file)==std::array<char,4>{'C','C','R','S'},"asset magic");
	auto version=Read<uint32_t>(file);
	Check(version==1 || version==2,"asset version");
	auto count=Read<uint32_t>(file);
	file.seekg(160,std::ios::cur);
	unsigned checked=0;
	for (unsigned shape=0;shape<count;++shape) {
		auto name=Read<std::array<char,64>>(file);
		auto vertices=Read<uint16_t>(file);
		Read<uint16_t>(file);
		auto strips=Read<uint16_t>(file), flags=Read<uint16_t>(file);
		auto colours=Read<uint8_t>(file);
		file.seekg(3,std::ios::cur);
		auto centre=Read<Vector>(file);
		float radius=Read<float>(file);
		auto points=Read<uint32_t>(file);
		if (version==2) {
			Check(Read<uint32_t>(file)<=16,"bounded scene path");
			file.seekg(32,std::ios::cur);
		}
		std::vector<Vector> rest(vertices),shading(vertices*((flags&0x1000)?3:1));
		for (auto& v:rest) v=Read<Vector>(file);
		for (auto& v:shading) v=Read<Vector>(file);
		file.seekg(vertices*((colours?16:0)+8),std::ios::cur);
		std::vector<uint16_t> lengths(strips),indices(points);
		for (auto& n:lengths) n=Read<uint16_t>(file);
		for (auto& n:indices) n=Read<uint16_t>(file);
		std::vector<std::array<unsigned,3>> triangles;
		unsigned offset=0;
		for (auto length:lengths) {
			for (unsigned j=2;j<length;++j) {
				unsigned a=indices[offset+j-2],b=indices[offset+j-1],c=indices[offset+j];
				Check(a<vertices && b<vertices && c<vertices,"strip indices");
				if (j&1) std::swap(b,c);
				if (a!=b && b!=c && a!=c) triangles.push_back({a,b,c});
			}
			offset+=length;
		}
		if (strips) Check(offset==points,"strip lengths partition the flat index array");
		else {
			Check(points%3==0,"triangle list size");
			for (unsigned i=0;i<points;i+=3) {
				Check(indices[i]<vertices && indices[i+1]<vertices && indices[i+2]<vertices,"triangle indices");
				triangles.push_back({indices[i],indices[i+1],indices[i+2]});
			}
		}
		Space space{{0,0,1},0,1};
		float floor=rest[0].z,top=floor;
		for (auto p:rest) { floor=std::min(floor,p.z); top=std::max(top,p.z); }
		for (float amount:{0.f,5.f,20.f,40.f,200.f}) {
			float scale=HeightScale(floor,top,amount);
			auto boundCentre=Compress(centre,space,floor,scale);
			std::vector<Vector> result=rest, normals(vertices);
			std::vector<float> heights;
			for (unsigned i=0;i<vertices;++i) {
				result[i]=Compress(rest[i],space,floor,scale);
				Check(BodyDent::Finite(result[i]) && result[i].z<=rest[i].z,"finite compression without upward movement");
				if (rest[i].z==floor || amount==0) Check(result[i].z==rest[i].z,"bottom and zero amount unchanged");
				if (rest[i].z-floor>.001f) Check(result[i].z>floor,"body retains thickness");
				auto delta=Add(result[i],boundCentre,-1);
				Check(Dot(delta,delta)<=radius*radius*1.00001f,"transformed bound contains compressed mesh");
				heights.push_back(rest[i].z);
			}
			std::sort(heights.begin(),heights.end());
			for (unsigned i=1;i<heights.size();++i) {
				if (heights[i]-heights[i-1]>.001f)
					Check(Compress({0,0,heights[i]},space,floor,scale).z>Compress({0,0,heights[i-1]},space,floor,scale).z,"separate surface heights stay ordered");
			}
			for (auto tri:triangles) {
				auto a=tri[0],b=tri[1],c=tri[2];
				auto before=Cross(Add(rest[b],rest[a],-1),Add(rest[c],rest[a],-1));
				auto after=Cross(Add(result[b],result[a],-1),Add(result[c],result[a],-1));
				if (Dot(before,before)>1e-8f) {
					Check(Dot(after,after)>0,"no new zero-area triangles");
					if (Dot(before,after)<=0) std::fprintf(stderr,"%s amount %.1f triangle %u/%u/%u z %.5f/%.5f/%.5f floor %.5f area %.6f -> %.6f\n",
						name.data(),amount,a,b,c,rest[a].z,rest[b].z,rest[c].z,floor,std::sqrt(Dot(before,before)),std::sqrt(Dot(after,after)));
					Check(Dot(before,after)>0,"face winding retained");
				}
				if (Normalize(after)) for (auto index:tri) normals[index]=Add(normals[index],after,1);
			}
			for (unsigned i=0;i<vertices;++i) {
				Vector n=normals[i],b{},t{};
				if (flags&0x1000) { b=shading[i+vertices]; t=shading[i+2*vertices]; }
				float handedness=Dot(Cross(shading[i],t),b);
				bool hasB=Dot(b,b)>1e-12f,hasT=Dot(t,t)>1e-12f;
				Check(Frame(n,b,t,shading[i],space.up,scale),"rebuild shading frame");
				Check(std::fabs(Dot(n,n)-1)<.0001f,"unit normal");
				Check(BodyDent::Finite(b) && BodyDent::Finite(t),"finite tangent frame");
				Check(std::fabs(Dot(n,b))<.0001f && std::fabs(Dot(n,t))<.0001f && std::fabs(Dot(b,t))<.0001f,"orthogonal tangent frame");
				if (std::fabs(handedness)>1e-6f) Check(Dot(Cross(n,t),b)*handedness>0,"normal-map handedness retained");
				Check(hasB ? std::fabs(Dot(b,b)-1)<.0001f : Dot(b,b)==0,"binormal length or authored absence");
				Check(hasT ? std::fabs(Dot(t,t)-1)<.0001f : Dot(t,t)==0,"tangent length or authored absence");
				++checked;
			}
		}
		CarCrushField::Grid field;
		field.minimum=field.maximum=rest[0];
		for (auto p:rest) {
			field.minimum.x=std::min(field.minimum.x,p.x); field.maximum.x=std::max(field.maximum.x,p.x);
			field.minimum.y=std::min(field.minimum.y,p.y); field.maximum.y=std::max(field.maximum.y,p.y);
			field.minimum.z=std::min(field.minimum.z,p.z); field.maximum.z=std::max(field.maximum.z,p.z);
		}
		const CarCrushField::Coverage coverage(field);
		for (auto tri : triangles) CarCrushField::Cover(field, coverage, rest[tri[0]], rest[tri[1]], rest[tri[2]]);
		for (unsigned pass=0;pass<2;++pass) {
			float x=field.minimum.x+(field.maximum.x-field.minimum.x)*(pass ? .75f : .25f);
			CarCrushField::Belt belt;
			belt.front={x+(pass ? 20 : 0),field.maximum.y+40,top};
			belt.rear={x-(pass ? 20 : 0),field.minimum.y-40,top};
			belt.halfWidth=25; belt.load=210000; belt.dt=1.f/60;
			float weight[CarCrushField::kCells]{};
			for (unsigned i=0;i<CarCrushField::kCells;++i) if (field.covered[i])
				weight[i]=CarCrushField::Weight(belt,CarCrushField::Point(field,i),floor,1);
			for (unsigned frame=0;frame<600;++frame) CarCrushField::Press(field,weight,belt.load,belt.dt,60);
			std::vector<Vector> result(vertices),normals(vertices);
			float peak=0;
			for (unsigned v=0;v<vertices;++v) {
				result[v]=CarCrushField::Deform(field,rest[v]);
				Check(result[v].z<=rest[v].z+.00001f && result[v].z>=floor-.00001f,"progressive height bounds");
				peak=std::max(peak,rest[v].z-result[v].z);
			}
			for (auto tri:triangles) {
				auto a=tri[0],b=tri[1],c=tri[2];
				auto before=Cross(Add(rest[b],rest[a],-1),Add(rest[c],rest[a],-1));
				auto after=Cross(Add(result[b],result[a],-1),Add(result[c],result[a],-1));
				if (Dot(before,before)>1e-8f) Check(Dot(after,after)>0,"progressive field retains triangle area");
				Check(std::fabs(before.z-after.z)<.0001f,"progressive field preserves projected winding");
				if (Normalize(after)) for (auto index:tri) normals[index]=Add(normals[index],after,1);
			}
			for (unsigned v=0;v<vertices;++v) {
				auto sample=CarCrushField::At(field,rest[v]);
				float height=rest[v].z-floor;
				Vector gradient{height*sample.dx,height*sample.dy,sample.scale-1};
				Vector n=normals[v],b{},t{};
				if (flags&0x1000) { b=shading[v+vertices]; t=shading[v+2*vertices]; }
				Check(FrameGradient(n,b,t,shading[v],{0,0,1},gradient,sample.scale),"progressive mesh shading");
				Check(BodyDent::Finite(n) && BodyDent::Finite(b) && BodyDent::Finite(t),"progressive shading finite");
				Check(std::fabs(Dot(n,b))<.0001f && std::fabs(Dot(n,t))<.0001f && std::fabs(Dot(b,t))<.0001f,"progressive shading orthogonal");
				auto delta=Add(result[v],centre,-1);
				Check(Dot(delta,delta)<=(radius+peak)*(radius+peak)*1.00001f,"expanded bound contains uneven crush");
			}
		}
		std::printf("PASS: %s, %u vertices, %zu triangles, five compression amounts and two track passes\n",name.data(),vertices,triangles.size());
	}
	for (float sign:{-1.f,1.f}) {
		Vector a{0,0,20},b{2,0,24},c{0,3,26};
		auto source=Cross(Add(b,a,-1),Add(c,a,-1)); Normalize(source);
		Vector tangent=Add(b,a,-1); Normalize(tangent);
		Vector binormal=Add({},Cross(source,tangent),sign);
		for (auto* p:{&a,&b,&c}) *p=Compress(*p,{{0,0,1},0,1},0,.25f);
		auto n=Cross(Add(b,a,-1),Add(c,a,-1)); Normalize(n);
		Check(Frame(n,binormal,tangent,source,{0,0,1},.25f),"analytic plane frame");
		Check(std::fabs(Dot(n,Add(b,a,-1)))<.0001f && std::fabs(Dot(n,Add(c,a,-1)))<.0001f,"normal perpendicular to deformed surface");
		Check(Dot(Cross(n,tangent),binormal)*sign>0,"both UV handednesses");
	}
	{
		Space upright{{0,0,1},0,1},rotated{{1,0,0},10,2};
		Vector a{3,4,30},b{10,1.5f,2};
		auto compressedA=Compress(a,upright,-10,.25f);
		auto compressedB=Compress(b,rotated,-10,.25f);
		Vector worldB{2*compressedB.y,2*compressedB.z,10+2*compressedB.x};
		auto gap=Add(compressedA,worldB,-1);
		Check(Dot(gap,gap)<1e-8f,"coincident parts with different rotations, origins and scales stay joined");
		Vector normal{0,0,1},binormal{1,0,0},tangent{0,1,0};
		Check(Frame(normal,binormal,tangent,normal,rotated.up,.25f),"rotated part frame");
		Check(std::fabs(Dot(normal,binormal))<.0001f && std::fabs(Dot(normal,tangent))<.0001f,"rotated part orthogonality");
	}
	std::printf("PASS: %u shading frames, bounds, surface ordering, nonzero triangle areas and winding\n",checked);
}
