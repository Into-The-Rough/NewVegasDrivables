#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <vector>
#include <xmmintrin.h>
#define __cdecl
#define __thiscall
using UInt32=uintptr_t;
using UInt16=uint16_t;
using UInt8=uint8_t;
static unsigned allocations=0, models=0, failAllocation=0;
template<class T> T* Ni_Alloc(size_t count=1) {
	if (failAllocation && !--failAllocation) return nullptr;
	auto p=(T*)std::malloc(sizeof(T)*count); if(p)++allocations; return p;
}
template<class T> void Ni_Free(T* p,size_t=1) {if(p){--allocations;std::free(p);}}
struct NiVector3 {
	float x=0,y=0,z=0;
	NiVector3()=default;
	NiVector3(float a,float b,float c):x(a),y(b),z(c){}
	explicit NiVector3(__m128 value){float v[4];_mm_storeu_ps(v,value);x=v[0];y=v[1];z=v[2];}
};
struct NiMatrix33 {
	float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};
	__m128 MultiplyVector(__m128 input)const {
		float v[4],out[3]={};_mm_storeu_ps(v,input);
		for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j)out[i]+=cr[i][j]*v[j];
		return _mm_set_ps(0,out[2],out[1],out[0]);
	}
};
struct NiTransform {
	NiMatrix33 rotate;NiVector3 translate;float scale=1;
	void GetInverse(NiTransform& out)const {
		out.scale=1/scale;
		for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j)out.rotate.cr[i][j]=rotate.cr[j][i];
		out.translate=NiVector3(out.rotate.MultiplyVector(_mm_set_ps(0,-translate.z/scale,-translate.y/scale,-translate.x/scale)));
	}
};
struct NiAVObject {NiTransform m_transformWorld;};
struct NiPoint2 {float x,y;};
struct NiColorAlpha {float r,g,b,a;};
struct NiTriangle {UInt16 point1,point2,point3;};
struct NiBound {NiVector3 center;float radius;};
struct NiRefObject {unsigned refs=0;virtual ~NiRefObject()=default;};
static void NiReleaseObject(NiRefObject* p) {assert(p && p->refs);if(!--p->refs)delete p;}
template<class T> void NiReplaceObject(T** slot,NiRefObject* object) {
	if(*slot==object)return;
	if(*slot)NiReleaseObject(*slot);
	*slot=static_cast<T*>(object);
	if(object)++object->refs;
}
struct TempNiRefObject {
	NiRefObject* p;
	TempNiRefObject(NiRefObject* a):p(a){++p->refs;}
	~TempNiRefObject(){NiReleaseObject(p);}
};
struct NiTriShapeData;
struct NiGeometryData:NiRefObject {
	enum{eData_UVSet=1,eData_NBT=0x1000,eKeep_All=0x3F};
	unsigned numVertices=0,dataFlags=0,keepFlags=0;
	NiBound bounds{};
	NiVector3 *vertices=nullptr,*normals=nullptr;
	NiPoint2* uvCoords=nullptr;
	NiColorAlpha* vertexColors=nullptr;
	void *additionalData=nullptr,*bufferData=nullptr;
	virtual NiTriShapeData* GetShapeData(){return nullptr;}
};
struct NiTriShapeData:NiGeometryData {
	unsigned numTriangles=0,pad42=0;
	NiTriangle* triangles=nullptr;
	NiTriShapeData(){++models;}
	~NiTriShapeData(){--models;Ni_Free(vertices);Ni_Free(normals);Ni_Free(uvCoords);Ni_Free(vertexColors);Ni_Free(triangles);}
	NiTriShapeData* GetShapeData()override{return this;}
	static NiTriShapeData* Create(unsigned n,NiVector3* v,NiVector3* f,NiColorAlpha* c,NiPoint2* uv,
		unsigned t,NiTriangle* tris,UInt16 sets,UInt16 nbt) {
		auto p=new NiTriShapeData;
		p->numVertices=n;p->vertices=v;p->normals=f;p->vertexColors=c;p->uvCoords=uv;
		p->numTriangles=t;p->triangles=tris;p->dataFlags=(sets&1)|nbt;return p;
	}
};
struct NiTriShape:NiAVObject {
	NiGeometryData* geometryData=nullptr;
	void *skinInstance=nullptr,*m_controller=nullptr,*m_collisionObject=nullptr;
	NiTriShape* GetTriShape(){return this;}
	void SetGeometryData(NiGeometryData* data){NiReplaceObject(&geometryData,data);}
	~NiTriShape(){NiReplaceObject(&geometryData,nullptr);}
};
struct NiFixedString {const char* value;static NiFixedString Intern(const char* value){return {value};}};
struct NiNode:NiAVObject {
	NiTriShape shape;bool supported=true;
	std::map<std::string,NiTriShape*> parts;
	NiTriShape* GetObjectByName(NiFixedString* name){
		if(!supported)return nullptr;
		if(parts.empty())return !strcmp(name->value,"PatrolCarBody") ? &shape : nullptr;
		auto found=parts.find(name->value);return found==parts.end() ? nullptr : found->second;
	}
};
struct TESForm {UInt32 refID=0;bool reference=true;bool GetIsReference(){return reference;}};
struct TESObjectREFR:TESForm {
	NiNode* root=nullptr;bool deleted=false,disabled=false;
	TESForm base;TESForm* baseForm=&base;unsigned profile=0xB10;bool hull=true;
	void UpdateDeleted(bool){}void SetAltered(bool){}void Set3D(void*,bool){}
	bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}NiNode* GetRefNiNode(){return root;}
};
struct Projectile:TESObjectREFR {
	enum { kProjFlag_Bit0FUnk=0x8000 };
	TESObjectREFR* sourceRef=nullptr;
	TESForm* sourceWeap=nullptr;
	bool hasImpacted=false;
	unsigned projFlags=0;
	float hitDamage=0;
	NiVector3 position,vector104;
	struct Impacts { bool empty=true;bool Empty(){return empty;} } impactDataList;
};
static std::map<UInt32,TESForm*> forms;
static TESForm* Lookup(UInt32 id){auto i=forms.find(id);return i==forms.end()?nullptr:i->second;}
static unsigned now=0,epoch=1,lamps=0,lampCalls=0;
static unsigned lampRefreshes=0,hiddenLamps=0;
static unsigned GetTickCount(){return now;}
struct NiPick {
	enum {PICK_ALL=0,SORT_NO=1,INTERSECT_TRIANGLE=1,COORDS_WORLD=1};
	unsigned pickType=9,sortType=9,intersectType=9,coordType=9,numResults=0;
	bool bFrontOnly=true,observeCull=false;
	bool retnNormal=false,retnSmoothNormal=true,retnTexture=false;
	struct Result {NiAVObject* result;float distance;NiVector3 intersect;NiVector3 normal{1,0,0};NiPoint2 uvCoords{};};
	struct Results:std::vector<Result*> {using std::vector<Result*>::operator=;unsigned Size(){return (unsigned)size();}} results;
	inline static Results next;
	inline static NiAVObject* expectedRoot=nullptr;
	explicit NiPick(NiAVObject* root){assert(root==expectedRoot);}
	bool Pick(const NiVector3&,const NiVector3& direction) {
		assert(pickType==PICK_ALL && sortType==SORT_NO && intersectType==INTERSECT_TRIANGLE
			&& coordType==COORDS_WORLD && !bFrontOnly && observeCull);
		assert(retnNormal && !retnSmoothNormal);
		assert(std::fabs(direction.x*direction.x+direction.y*direction.y+direction.z*direction.z-1)<.0001f);
		results=next;numResults=(unsigned)results.size();return numResults!=0;
	}
};
void Log(const char* format,...){
#ifdef BODY_DEFORMATION_DIAGNOSTICS
	if(strstr(format,"limited") || strstr(format,"invalid authored") || strstr(format,"rejected")){
		va_list args;va_start(args,format);vfprintf(stderr,format,args);va_end(args);fputc('\n',stderr);
	}
#endif
}
namespace Drivables {
	const auto LookupForm=&Lookup;
	void BreakBodyHeadlamps(UInt32,UInt8 mask){lamps|=mask;if(mask)++lampCalls;}
	void RefreshBodyHeadlamps(UInt32);
}
namespace Drivables { UInt32 BuiltinVehicleLow(UInt32 id){return id;} }
namespace Drivables::CarCrush { bool IsCrushed(UInt32){return false;} bool IsClaiming(UInt32){return false;} }
namespace Drivables::OneBody {
	bool IsHull(UInt32 id){auto f=Lookup(id);return f&&f->GetIsReference()&&((TESObjectREFR*)f)->hull;}
	UInt32 ProfileFormForHull(UInt32 id){return IsHull(id)?((TESObjectREFR*)Lookup(id))->profile:0;}
}
#include "../dynamics/BumperContact.h"
namespace Drivables::BumperContacts {
	TESObjectREFR* ResolveCurrent(const BumperContact::Binding& b) {
		auto form=Lookup(b.refID);
		auto ref=form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		return ref && !ref->deleted && !ref->disabled && b.epoch==epoch && b.root==(uintptr_t)ref->root ? ref : nullptr;
	}
}
#include "../drivables/BodyDeformation.cpp"
namespace Drivables {
	void RefreshBodyHeadlamps(UInt32 id){
		++lampRefreshes;hiddenLamps=BodyDeformation::HiddenHeadlamps(BodyDeformation::Resolve(id));
	}
}

int main(int argc,char** argv)
{
	std::setvbuf(stdout,nullptr,_IONBF,0);
	assert(argc==2);
	const auto* profile = BodyDent::GetProfile(BodyDent::kPatrolProfile);
	assert(profile && profile->count == 2);
	auto readPart = [&](unsigned index) {
		std::string stem = std::string(argv[1]) + "/" + profile->name + "-" + std::to_string(index);
		std::ifstream input(stem + ".bin", std::ios::binary);
		uint32_t n = 0, t = 0;
		NiBound bound;
		input.read((char*)&n, sizeof(n));
		input.read((char*)&t, sizeof(t));
		input.read((char*)&bound, sizeof(bound));
		assert(input && n == profile->parts[index].vertices && t == profile->parts[index].triangles);
		auto data = NiTriShapeData::Create(n, Ni_Alloc<NiVector3>(n), Ni_Alloc<NiVector3>(n * 3), nullptr,
			Ni_Alloc<NiPoint2>(n), t, Ni_Alloc<NiTriangle>(t), 1, 0x1000);
		data->bounds = bound;
		input.read((char*)data->vertices, n * sizeof(NiVector3));
		input.read((char*)data->normals, n * 3 * sizeof(NiVector3));
		input.read((char*)data->triangles, t * sizeof(NiTriangle));
		assert(input);
		std::memset(data->uvCoords, 0, n * sizeof(NiPoint2));
		return data;
	};
	auto base = readPart(0);
	auto dirt = readPart(1);
	unsigned n = base->numVertices;
	{
		NiNode first, second, reloaded;
		NiTriShape firstDirt, secondDirt, reloadedDirt;
		auto bind = [&](NiNode& root, NiTriShape& layer) {
			root.parts[profile->parts[0].name] = &root.shape;
			root.parts[profile->parts[1].name] = &layer;
			root.shape.SetGeometryData(base);
			layer.SetGeometryData(dirt);
		};
		bind(first, firstDirt);
		bind(second, secondDirt);
		bind(reloaded, reloadedDirt);
		TESObjectREFR ref;ref.refID=1;ref.root=&first;forms[1]=&ref;
		using namespace Drivables::BodyDeformation;
		uintptr_t otherBody=102;
		auto impact=[&](float x,float y,float z,float nx,float ny,float speed=25) {
			BumperContact::Contact c;
			c.vehicle[0].refID=(unsigned)ref.refID;c.vehicle[0].profile=BodyDent::kPatrolProfile;c.vehicle[0].epoch=epoch;
			c.vehicle[0].root=(uintptr_t)ref.root;c.vehicle[0].body=101;c.body[0]=101;c.body[1]=otherBody;c.tick=now;
			c.local[0][0]=x;c.local[0][1]=y;c.local[0][2]=z;
			c.outward[0][0]=nx;c.outward[0][1]=ny;
			QueueContact(c,0,speed);
		};
		//fresh front-left contact episode; dents the corner and hides the left headlamp
		auto dent=[&](){now+=800;impact(175,68,40,1,0);Update();};
		unsigned pristine=allocations;
		assert(!HiddenHeadlamps(&ref));
		dent();
		assert(lamps==1 && lampCalls==1);
		assert(HiddenHeadlamps(&ref)==1 && hiddenLamps==1);
		TESObjectREFR recycled;recycled.refID=ref.refID;recycled.root=&first;
		assert(!HiddenHeadlamps(&recycled));
		auto privateData=first.shape.geometryData;
		assert(firstDirt.geometryData != dirt && secondDirt.geometryData == dirt);
		assert(privateData!=base && second.shape.geometryData==base && models==4);
		assert(privateData->vertices!=base->vertices && privateData->normals!=base->normals && privateData->uvCoords!=base->uvCoords);
		//a second panel dent publishes new private data and releases the first copy
		now+=800;impact(175,-68,40,1,0);Update();assert(models==4 && first.shape.geometryData!=privateData);
		Repair(ref.refID);assert(first.shape.geometryData==base && allocations==pristine && models==2);
		assert(!HiddenHeadlamps(&ref) && hiddenLamps==0);
		for(unsigned fail=1;fail<=8;++fail){failAllocation=fail;dent();assert(first.shape.geometryData==base && allocations==pristine);}failAllocation=0;
		base->additionalData=base;dent();assert(first.shape.geometryData==base);base->additionalData=nullptr;
		dent();assert(first.shape.geometryData!=base);ref.root=&reloaded;Repair(ref.refID);assert(reloaded.shape.geometryData==base);
		bind(first, firstDirt);assert(models==2);
		ref.root=&first;dent();assert(HiddenHeadlamps(&ref)==1);bind(first, firstDirt);assert(!HiddenHeadlamps(&ref));
		Reset();assert(first.shape.geometryData==base && models==2 && hiddenLamps==0);
		dent();assert(first.shape.geometryData!=base);Reset();assert(first.shape.geometryData==base && allocations==pristine);
		now+=800;impact(175,68,40,1,0);Reset();Update();assert(first.shape.geometryData==base);
		now+=800;impact(175,68,40,1,0);ref.deleted=true;Update();ref.deleted=false;assert(first.shape.geometryData==base);
		now+=800;impact(175,68,40,1,0);ref.disabled=true;Update();ref.disabled=false;assert(first.shape.geometryData==base);
		Reset();lamps=lampCalls=0;now=1000;
		impact(175,68,40,1,0);Update();assert(first.shape.geometryData!=base && lamps==1);
		assert(HiddenHeadlamps(&ref)==1 && hiddenLamps==1);
		auto firstDent=first.shape.geometryData;
		std::vector<NiVector3> leftPositions(firstDent->vertices,firstDent->vertices+n);
		impact(175,68,40,1,0);Update();assert(first.shape.geometryData==firstDent && lampCalls==1);
		now+=800;impact(175,-68,40,1,0);Update();assert(first.shape.geometryData!=firstDent && lamps==3);
		assert(HiddenHeadlamps(&ref)==3 && hiddenLamps==3);
		auto bothDents=first.shape.geometryData;
		for(unsigned i=0;i<n;++i)if(base->vertices[i].y>20)
			assert(!memcmp(&bothDents->vertices[i],&leftPositions[i],sizeof(NiVector3)));
		Repair(1);assert(first.shape.geometryData==base && !HiddenHeadlamps(&ref));
		lamps=lampCalls=0;now+=800;impact(-175,68,45,-1,0);Update();assert(first.shape.geometryData!=base && lamps==0);
		assert(!HiddenHeadlamps(&ref) && hiddenLamps==0);
		Repair(1);now+=800;impact(75,-85,60,0,-1);Update();assert(first.shape.geometryData!=base && lamps==0);
		Repair(1);now+=800;impact(175,68,130,1,0);Update();assert(first.shape.geometryData!=base);
		Repair(1);lamps=0;now+=800;impact(175,68,40,1,0,12);impact(175,-68,40,1,0,25);
		Update();assert(first.shape.geometryData!=base && lamps==2);
		Repair(1);now+=800;impact(175,68,40,1,0,5);Update();assert(first.shape.geometryData==base);
		now+=800;impact(175,68,40,1,0);Repair(1);Update();assert(first.shape.geometryData==base);
		now+=800;impact(175,68,40,1,0);now+=501;Update();assert(first.shape.geometryData==base);
		now+=800;impact(175,68,40,1,0);++epoch;Update();assert(first.shape.geometryData==base);
		now+=800;impact(175,68,40,1,0);ref.root=&reloaded;Update();assert(reloaded.shape.geometryData==base);ref.root=&first;
		float totalPeak=0;
		for(unsigned hit=0;hit<30;++hit) {
			now+=800;impact(175,68,40,1,0,40);Update();
			auto data=first.shape.geometryData;
			for(unsigned i=0;i<n;++i) {
				auto delta=BodyDent::Add(Read(data->vertices[i]),Read(base->vertices[i]),-1);
				assert(BodyDent::Dot(delta,delta)<=BodyDent::kMaxDisplacement*BodyDent::kMaxDisplacement);
				totalPeak=std::max(totalPeak,std::sqrt(BodyDent::Dot(delta,delta)));
			}
		}
		assert(totalPeak>20 && totalPeak<=24);
		Repair(1);assert(allocations==pristine && models==2);
		struct Recorded {float x,y,z,nx,ny,speed,oldPeak;unsigned tick,other;};
		const Recorded recorded[] = {
			{186.3f,-61.7f,104,1,0,11.30f,3.71f,60998125,0x1C323A00},
			{169.3f,4.7f,29.1f,1,0,8.76f,.99f,61005078,0x22B58A00},
			{172.1f,-26.4f,97.6f,1,0,14.35f,5.58f,61018937,0x203A2500},
			{182.4f,16.7f,106,1,0,8.88f,.86f,61029109,0x21CD4D80},
			{169.8f,-31,32.3f,1,0,9.19f,2.94f,61036625,0x22C80F80},
			{168.8f,94,26.5f,.91f,.42f,9.03f,1.19f,61037343,0x25EFC480},
			{174.9f,-2.5f,86.3f,1,0,13.82f,4.63f,61052750,0x203A2280}
		};
		forms.erase(ref.refID);ref.refID=0xFF0025B7;forms[ref.refID]=&ref;
		Reset();
		for (const auto& hit : recorded) {
			now=hit.tick;otherBody=hit.other;lamps=0;
			impact(hit.x,hit.y,hit.z,hit.nx,hit.ny,hit.speed);Update();
			auto data=first.shape.geometryData;
			assert(data!=base);
			float peak=0,lateral=0;
			for(unsigned i=0;i<n;++i) {
				auto d=BodyDent::Add(Read(data->vertices[i]),Read(base->vertices[i]),-1);
				peak=std::max(peak,std::sqrt(BodyDent::Dot(d,d)));lateral=std::max(lateral,std::fabs(d.y));
			}
			std::printf("recorded impact %u speed %.2f: old live peak %.2f, new isolated peak %.2f, sideways %.2f, lamps %u\n",
				hit.tick,hit.speed,hit.oldPeak,peak,lateral,lamps);
			assert(peak>hit.oldPeak*3 && peak>8);
			if(std::fabs(hit.y)>50)assert(lateral>6);
			Repair(ref.refID);
		}
		Reset();
		for (const auto& hit : recorded) {
			now=hit.tick;otherBody=hit.other;impact(hit.x,hit.y,hit.z,hit.nx,hit.ny,hit.speed);Update();
		}
		totalPeak=0;
		for(unsigned i=0;i<n;++i) {
			auto d=BodyDent::Add(Read(first.shape.geometryData->vertices[i]),Read(base->vertices[i]),-1);
			totalPeak=std::max(totalPeak,std::sqrt(BodyDent::Dot(d,d)));
		}
		std::printf("recorded sequence total crush %.2f gu\n",totalPeak);
		assert(totalPeak>20 && totalPeak<=24);
		Repair(ref.refID);assert(allocations==pristine && models==2);
		dent();auto carried=first.shape.geometryData;
		Rebind(&ref);Update();assert(first.shape.geometryData==carried);
		ref.root=&reloaded;assert(!HiddenHeadlamps(&ref));Rebind(&ref);Update();
		assert(reloaded.shape.geometryData==carried && allocations==pristine+8 && models==4);
		assert(HiddenHeadlamps(&ref)==1 && hiddenLamps==1);
		Repair(ref.refID);assert(reloaded.shape.geometryData==base && hiddenLamps==0 && !HiddenHeadlamps(&ref));
		bind(first, firstDirt);ref.root=&first;assert(models==2);
		unsigned copiedVertices=0;float copiedPeak=0,copiedTotal=0;bool copiedLimited=false;
		auto fresh=Build(base,base,BodyDent::Trial(0),copiedVertices,copiedPeak,copiedTotal,copiedLimited);
		assert(fresh);reloaded.shape.SetGeometryData(fresh);
		dent();carried=first.shape.geometryData;ref.root=&reloaded;Rebind(&ref);Update();
		assert(reloaded.shape.geometryData==carried);
		Repair(ref.refID);assert(reloaded.shape.geometryData==fresh);
		bind(first, firstDirt);reloaded.shape.SetGeometryData(base);ref.root=&first;
		dent();carried=first.shape.geometryData;assert(carried!=base);
		auto different=Build(base,base,BodyDent::Trial(.5f),copiedVertices,copiedPeak,copiedTotal,copiedLimited);
		assert(different);reloaded.shape.SetGeometryData(different);
		ref.root=&reloaded;Rebind(&ref);Update();assert(reloaded.shape.geometryData==different);
		Reset();assert(reloaded.shape.geometryData==different);
		bind(first, firstDirt);reloaded.shape.SetGeometryData(base);ref.root=&first;
		assert(models==2 && allocations==pristine);
		dent();assert(first.shape.geometryData!=base);ref.root=&reloaded;Rebind(&ref);Repair(ref.refID);Update();
		assert(reloaded.shape.geometryData==base);bind(first, firstDirt);ref.root=&first;
		dent();assert(first.shape.geometryData!=base);ref.root=&reloaded;reloaded.supported=false;Rebind(&ref);Update();
		bind(first, firstDirt);assert(models==2 && allocations==pristine);
		Rebind(&ref);Update();assert(reloaded.shape.geometryData==base);
		reloaded.supported=true;ref.root=&first;
		BodyDent::Field field=BodyDent::Trial(1);
		first.m_transformWorld.translate={1000,2000,30};first.shape.m_transformWorld=first.m_transformWorld;
		first.shape.m_transformWorld.translate.x+=10;
		assert(ToShape(field,&first,&first.shape));assert(fabsf(field.center.x-(BodyDent::kCenter.x-10))<.001f);
		assert(fabsf(field.center.y-BodyDent::kCenter.y)<.001f && fabsf(field.direction.x+.8f)<.001f);
		first.m_transformWorld={};first.shape.m_transformWorld={};
		float rotation[3][3]={{0,-1,0},{1,0,0},{0,0,1}};
		memcpy(first.shape.m_transformWorld.rotate.cr,rotation,sizeof(rotation));
		field=BodyDent::Trial(1);assert(ToShape(field,&first,&first.shape));
		assert(fabsf(field.center.x-BodyDent::kCenter.y)<.001f && fabsf(field.center.y+BodyDent::kCenter.x)<.001f);
		assert(fabsf(field.direction.x+.6f)<.001f && fabsf(field.direction.y-.8f)<.001f);
		first.shape.m_transformWorld={};Reset();
		unsigned vertex=0;float best=1e9f;
		for(unsigned i=0;i<n;++i){
			auto d=BodyDent::Add(Read(base->vertices[i]),{170,60,70},-1);
			float distance=BodyDent::Dot(d,d);if(distance<best){best=distance;vertex=i;}
		}
		NiVector3 skin=base->vertices[vertex];
		NiVector3 origin{skin.x+100,skin.y,skin.z},end{skin.x+10,skin.y,skin.z};
		NiPick::Result bodyHit{&first.shape,100,skin},blocked{&second.shape,80,skin};
		NiPick::expectedRoot=&first;NiPick::next={&bodyHit};
		auto capture=[&](){return CaptureMelee(&ref,origin,end,origin,124);};
		auto hit=capture();assert(hit.id==ref.refID && hit.identity==(uintptr_t)&ref);
		assert(std::fabs(hit.point.x-skin.x)<.001f && hit.inward.x== -1);
		origin.z+=100;hit=capture();assert(!hit.id);
		hit=CaptureMelee(&ref,origin,end,bodyHit.intersect,124);
		assert(hit.id && hit.inward.x== -1 && hit.inward.y==0 && hit.inward.z==0);
		origin.z-=100;bodyHit.normal={-1,0,0};hit=capture();assert(hit.id && hit.inward.x== -1);
		bodyHit.normal={};assert(!capture().id);bodyHit.normal={1,0,0};hit=capture();
		QueueMelee(hit,2.2f);Update();assert(first.shape.geometryData==base);
		QueueMelee(hit,9.99f);Update();assert(first.shape.geometryData==base);
		QueueMelee(hit,std::numeric_limits<float>::quiet_NaN());Update();assert(first.shape.geometryData==base);
		QueueMelee(hit,10);Update();assert(first.shape.geometryData!=base);
		auto pos=first.shape.geometryData->vertices[vertex];
		assert(std::fabs(skin.x-pos.x-3)<.001f && pos.y==skin.y && pos.z==skin.z);
		Repair(ref.refID);
		hit=capture();QueueMelee(hit,14.1f);Update();assert(first.shape.geometryData!=base);
		float recordedPeak=skin.x-first.shape.geometryData->vertices[vertex].x;
		assert(recordedPeak>4.4f && recordedPeak<4.5f);
		for(unsigned i=0;i<4;++i){
			now+=16;bodyHit.intersect=first.shape.geometryData->vertices[vertex];
			bodyHit.distance=origin.x-bodyHit.intersect.x;
			hit=capture();QueueMelee(hit,14.1f);Update();
		}
		float repeatedRecorded=skin.x-first.shape.geometryData->vertices[vertex].x;
		assert(repeatedRecorded>recordedPeak*2 && repeatedRecorded<=BodyDent::kMaxDisplacement);
		std::printf("logged melee damage 14.1: first dent %.3f gu, five blows %.3f gu; logged 2.2 punches rejected\n",recordedPeak,repeatedRecorded);
		Repair(ref.refID);bodyHit.intersect=skin;bodyHit.distance=100;
		hit=capture();QueueMelee(hit,50);Update();assert(first.shape.geometryData!=base);
		pos=first.shape.geometryData->vertices[vertex];float strongPeak=skin.x-pos.x;
		assert(BodyDent::MeleeDepth(50)==BodyDent::kMeleeDepth && strongPeak>3 && strongPeak<=BodyDent::kMeleeDepth);
		assert(second.shape.geometryData==base);
		for(unsigned i=0;i<30;++i){
			bodyHit.intersect=first.shape.geometryData->vertices[vertex];
			bodyHit.distance=origin.x-bodyHit.intersect.x;
			hit=capture();QueueMelee(hit,100);Update();
		}
		float meleePeak=0;
		for(unsigned i=0;i<n;++i){
			auto d=BodyDent::Add(Read(first.shape.geometryData->vertices[i]),Read(base->vertices[i]),-1);
			meleePeak=std::max(meleePeak,std::sqrt(BodyDent::Dot(d,d)));
		}
		assert(meleePeak>strongPeak && meleePeak<=24);
		std::printf("melee: raw 10 = 3.00 gu, raw 50 = %.2f gu; repeated heavy hits peak %.2f gu\n",strongPeak,meleePeak);
		Repair(ref.refID);bodyHit.intersect=skin;bodyHit.distance=100;
		NiPick::next={&bodyHit,&blocked};assert(!capture().id);
		NiPick::next={&blocked,&bodyHit};assert(!capture().id);
		NiPick::next={&bodyHit};assert(!CaptureMelee(&ref,origin,end,origin,80).id);
		bodyHit.distance=150;assert(!capture().id);bodyHit.distance=100;
		ref.profile=0xB03;assert(!capture().id);ref.profile=0xB10;
		ref.hull=false;assert(!capture().id);ref.hull=true;
		first.shape.skinInstance=&first;assert(!capture().id);first.shape.skinInstance=nullptr;
		hit=capture();QueueMelee(hit,50);ref.disabled=true;Update();ref.disabled=false;assert(first.shape.geometryData==base);
		hit=capture();QueueMelee(hit,50);ref.root=&reloaded;Update();ref.root=&first;assert(reloaded.shape.geometryData==base);
		hit=capture();QueueMelee(hit,50);ref.base.refID=999;Update();ref.base.refID=0;assert(first.shape.geometryData==base);
		hit=capture();now+=501;QueueMelee(hit,50);Update();assert(first.shape.geometryData==base);
		hit=capture();Reset();QueueMelee(hit,50);Update();assert(first.shape.geometryData==base);
		hit=capture();QueueMelee(hit,50);Repair(ref.refID);Update();assert(first.shape.geometryData==base);
		Projectile bullet;bullet.sourceRef=&ref;bullet.sourceWeap=&ref.base;
		bullet.hitDamage=10;bullet.position=origin;bullet.vector104={-1,0,0};
		bodyHit.distance=96;
		auto shot=CaptureShot(&bullet,&ref,skin);assert(shot.surface.id&&shot.damage==10);
		QueueShot(shot);QueueShot(shot);Update();
		float bulletPeak=skin.x-first.shape.geometryData->vertices[vertex].x;
		assert(bulletPeak>.25f&&bulletPeak<3&&second.shape.geometryData==base);
		Update();assert(skin.x-first.shape.geometryData->vertices[vertex].x==bulletPeak);
		Repair(ref.refID);
		bullet.hitDamage=50;shot=CaptureShot(&bullet,&ref,skin);QueueShot(shot);Update();
		float riflePeak=skin.x-first.shape.geometryData->vertices[vertex].x;
		assert(riflePeak>bulletPeak&&riflePeak<=BodyDent::kShotDepth);
		for(unsigned i=0;i<30;++i) {
			bodyHit.intersect=first.shape.geometryData->vertices[vertex];
			bodyHit.distance=96+skin.x-bodyHit.intersect.x;
			shot=CaptureShot(&bullet,&ref,skin);QueueShot(shot);Update();
		}
		float repeatedShots=skin.x-first.shape.geometryData->vertices[vertex].x;
		assert(repeatedShots>riflePeak&&repeatedShots<=BodyDent::kMaxDisplacement);
		Repair(ref.refID);bodyHit.intersect=skin;bodyHit.distance=96;
		std::printf("ballistics: raw 10 = %.2f gu, raw 50 = %.2f gu; duplicate frame coalesced\n",bulletPeak,riflePeak);
		NiPick::next={&blocked,&bodyHit};assert(!CaptureShot(&bullet,&ref,skin).surface.id);
		NiPick::next={&bodyHit,&blocked};assert(!CaptureShot(&bullet,&ref,skin).surface.id);
		NiPick::next={&bodyHit};
		for(float damage : {0.f,-1.f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}) {
			bullet.hitDamage=damage;assert(!CaptureShot(&bullet,&ref,skin).surface.id);
		}
		bullet.hitDamage=50;bullet.hasImpacted=true;assert(!CaptureShot(&bullet,&ref,skin).surface.id);bullet.hasImpacted=false;
		bullet.impactDataList.empty=false;assert(!CaptureShot(&bullet,&ref,skin).surface.id);bullet.impactDataList.empty=true;
		bullet.projFlags=Projectile::kProjFlag_Bit0FUnk;assert(!CaptureShot(&bullet,&ref,skin).surface.id);bullet.projFlags=0;
		assert(!CaptureShot(&bullet,nullptr,skin).surface.id);
		shot=CaptureShot(&bullet,&ref,skin);QueueShot(shot);ref.disabled=true;Update();ref.disabled=false;assert(first.shape.geometryData==base);
		shot=CaptureShot(&bullet,&ref,skin);QueueShot(shot);ref.root=&reloaded;Update();ref.root=&first;assert(reloaded.shape.geometryData==base);
		shot=CaptureShot(&bullet,&ref,skin);now+=501;QueueShot(shot);Update();assert(first.shape.geometryData==base);
		shot=CaptureShot(&bullet,&ref,skin);Reset();QueueShot(shot);Update();assert(first.shape.geometryData==base);
		shot=CaptureShot(&bullet,&ref,skin);QueueShot(shot);Repair(ref.refID);Update();assert(first.shape.geometryData==base);
		bodyHit.distance=100;
		first.shape.m_transformWorld.translate={1000,2000,30};
		memcpy(first.shape.m_transformWorld.rotate.cr,rotation,sizeof(rotation));
		first.shape.m_transformWorld.scale=2;
		first.m_transformWorld=first.shape.m_transformWorld;
		bodyHit.intersect={1000-2*skin.y,2000+2*skin.x,30+2*skin.z};
		bodyHit.normal={0,1,0};
		origin={bodyHit.intersect.x,bodyHit.intersect.y+100,bodyHit.intersect.z};
		end={bodyHit.intersect.x,bodyHit.intersect.y+10,bodyHit.intersect.z};
		hit=capture();assert(hit.id && std::fabs(hit.point.x-skin.x)<.001f && std::fabs(hit.point.y-skin.y)<.001f
			&& std::fabs(hit.point.z-skin.z)<.001f && hit.inward.x== -1 && hit.inward.y==0);
		first.m_transformWorld={};first.shape.m_transformWorld={};NiPick::next.clear();forms.clear();Reset();
	}
	assert(allocations==0 && models==0);
	std::puts("PASS: shared model isolation, owned arrays, replacement/restoration, allocation failure, packed-data refusal, changed roots, external replacement, reset, invalid/stale requests, contact epochs, left/right/rear/side/high-nose impacts, matching lamps, manifold merging, repeated-hit cap, repair cancellation, native transform contract, travel rebind/shared and fresh templates, incompatible-template refusal, repair after rebind and cleanup");
	return 0;
}
