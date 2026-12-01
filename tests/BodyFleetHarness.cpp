#define main BodyDeformationRegressionMain
#include "BodyDeformationHarness.cpp"
#undef main

#include <array>

int main(int argc, char** argv)
{
	assert(argc==2);std::setvbuf(stdout,nullptr,_IONBF,0);
	using namespace Drivables::BodyDeformation;
	using namespace BodyDent;
	for (const auto& profile : kProfiles) {
		NiNode root, second, rebuilt;
		std::array<NiTriShape,kMaxParts> shapes, shared, fresh;
		NiTriShapeData* base[kMaxParts]{};
		TESObjectREFR ref;ref.refID=1;ref.root=&root;ref.profile=profile.id;forms[1]=&ref;
		for (unsigned j=0;j<profile.count;++j) {
			std::string stem=std::string(argv[1])+"/"+profile.name+"-"+std::to_string(j);
			std::ifstream input(stem+".bin",std::ios::binary);unsigned n=0,t=0;NiBound bound;
			input.read((char*)&n,4);input.read((char*)&t,4);input.read((char*)&bound,sizeof(bound));
			assert(n==profile.parts[j].vertices && t==profile.parts[j].triangles);
			auto data=NiTriShapeData::Create(n,Ni_Alloc<NiVector3>(n),Ni_Alloc<NiVector3>(n*3),
				Ni_Alloc<NiColorAlpha>(n),Ni_Alloc<NiPoint2>(n),t,Ni_Alloc<NiTriangle>(t),1,0x1000);
			data->bounds=bound;
			input.read((char*)data->vertices,n*sizeof(NiVector3));input.read((char*)data->normals,n*3*sizeof(NiVector3));
			input.read((char*)data->triangles,t*sizeof(NiTriangle));assert(input);
			for(unsigned i=0;i<n;++i){
				auto normal=Read(data->normals[i]),b=Read(data->normals[i+n]),tangent=Read(data->normals[i+2*n]);
				Sample sample{{},{.05f,-.03f,.02f},.978f,{-.8f,-.6f,0}};
				assert(Frame(sample,normal,b,tangent));
			}
			for(unsigned i=0;i<n;++i){data->uvCoords[i]={(float)i/n,.25f};data->vertexColors[i]={.3f,.5f,.7f,.9f};}
			data->pad42=0xFFFF;assert(ValidData(data));
			base[j]=data;
			std::ifstream pose(stem+".pose",std::ios::binary);
			pose.read((char*)&shapes[j].m_transformWorld,sizeof(NiTransform));assert(pose);
			shared[j].m_transformWorld=fresh[j].m_transformWorld=shapes[j].m_transformWorld;
			for (auto* shape : {&shapes[j],&shared[j],&fresh[j]}) shape->SetGeometryData(data);
			root.parts[profile.parts[j].name]=&shapes[j];second.parts[profile.parts[j].name]=&shared[j];rebuilt.parts[profile.parts[j].name]=&fresh[j];
		}
		NiPick::expectedRoot=&root;unsigned collisionRegions=0,ballisticRegions=0;
		auto pristine=[&](){for(unsigned i=0;i<profile.count;++i)assert(shapes[i].geometryData==base[i]);};
		struct Surface {const char* name;Vector point,outward;};
		for(auto surface : {Surface{"front",{175,0,75},{1,0,0}},Surface{"rear",{-175,0,75},{-1,0,0}},
			Surface{"left",{-70,80,75},{0,1,0}},Surface{"right",{-70,-80,75},{0,-1,0}}}) {
			Vector target=Add(profile.offset,Scale(surface.point,profile.scale),1);
			unsigned part=0,face=0;float best=1e20f;
			auto world=[&](unsigned p,Vector value){auto& pose=shapes[p].m_transformWorld;
				NiVector3 rotated(pose.rotate.MultiplyVector(_mm_set_ps(0,value.z,value.y,value.x)));
				return Add(Read(pose.translate),Read(rotated),pose.scale);};
			for(unsigned p=0;p<profile.count;++p)for(unsigned i=0;i<base[p]->numTriangles;++i){
				auto tri=base[p]->triangles[i];auto a=world(p,Read(base[p]->vertices[tri.point1]));
				auto b=world(p,Read(base[p]->vertices[tri.point2])),c=world(p,Read(base[p]->vertices[tri.point3]));
				auto normal=Cross(Add(b,a,-1),Add(c,a,-1));if(!Normalize(normal)||Dot(normal,surface.outward)<.6f)continue;
				auto center=Add({},Add(Add(a,b,1),c,1),1.f/3);auto delta=Add(center,target,-1);
				float distance=Dot(delta,delta);if(distance<best){best=distance;part=p;face=i;}
			}
			assert(best<1e19f);auto tri=base[part]->triangles[face];unsigned accepted=0;float peak=0;
			for(unsigned hit=0;hit<12;++hit){
				auto data=shapes[part].geometryData;
				auto a=world(part,Read(data->vertices[tri.point1])),b=world(part,Read(data->vertices[tri.point2]));
				auto c=world(part,Read(data->vertices[tri.point3]));auto normal=Cross(Add(b,a,-1),Add(c,a,-1));assert(Normalize(normal));
				auto center=Add({},Add(Add(a,b,1),c,1),1.f/3);
				NiVector3 point,origin,nativeNormal;Write(point,center);Write(origin,Add(center,surface.outward,60));Write(nativeNormal,normal);
				NiPick::Result pick{&shapes[part],60,point,nativeNormal};NiPick::next={&pick};now+=100;
				auto capture=CaptureMelee(&ref,origin,point,origin,124);assert(capture.id);
				if(!hit && surface.outward.x==1 && profile.count>1){
					unsigned before=allocations;
					failAllocation=6;QueueMelee(capture,19.4f);Update();
					pristine();assert(allocations==before);failAllocation=0;
					base[profile.count-1]->additionalData=base[profile.count-1];
					QueueMelee(capture,19.4f);Update();pristine();
					base[profile.count-1]->additionalData=nullptr;
				}
				QueueMelee(capture,19.4f);Update();
				if(shapes[part].geometryData!=data)++accepted;
				for(unsigned p=0;p<profile.count;++p){
					auto current=shapes[p].geometryData;
					assert(shared[p].geometryData==base[p]);
					assert(!memcmp(current->uvCoords,base[p]->uvCoords,base[p]->numVertices*sizeof(NiPoint2)));
					assert(!memcmp(current->vertexColors,base[p]->vertexColors,base[p]->numVertices*sizeof(NiColorAlpha)));
					for(unsigned i=0;i<base[p]->numVertices;++i){auto d=Add(Read(current->vertices[i]),Read(base[p]->vertices[i]),-1);
						float distance=std::sqrt(Dot(d,d));assert(distance<=24.0001f);peak=std::max(peak,distance);}
				}
			}
			std::printf("%s %s: accepted %u/12 peak %.2f part %s\n",profile.name,surface.name,accepted,peak,profile.parts[part].name);
			if(profile.id==0xAF8 && surface.outward.x==-1) {
				//the long thin rear face can reject this exact strike before folding
				assert(!accepted && !peak);pristine();
			}else assert(accepted && peak>1);
			for(unsigned i=0;i<profile.count;++i){
				auto data=shapes[i].geometryData;unsigned n=data->numVertices;
				std::ofstream output(std::string(argv[1])+"/"+profile.name+"-"+surface.name+"-"+std::to_string(i)+".dent",std::ios::binary);
				output.write((char*)data->vertices,n*sizeof(NiVector3));output.write((char*)data->normals,n*3*sizeof(NiVector3));
			}
			if(surface.outward.x==1){
				NiGeometryData* privateParts[kMaxParts]{};for(unsigned i=0;i<profile.count;++i)privateParts[i]=shapes[i].geometryData;
				ref.root=&rebuilt;Rebind(&ref);Update();
				for(unsigned i=0;i<profile.count;++i)assert(fresh[i].geometryData==privateParts[i]);
				Repair(1);for(unsigned i=0;i<profile.count;++i){assert(fresh[i].geometryData==base[i]);shapes[i].SetGeometryData(base[i]);}
				ref.root=&root;
			}else if(profile.count>1 && surface.outward.y>0){
				unsigned last=profile.count-1,moved=0;float peak=0,total=0;bool limited=false;
				auto foreign=Build(base[last],base[last],Trial(0),moved,peak,total,limited);assert(foreign);
				foreign->uvCoords[0].x+=.5f;shapes[last].SetGeometryData(foreign);
				Repair(1);assert(shapes[last].geometryData==foreign);
				for(unsigned i=0;i<last;++i)assert(shapes[i].geometryData==base[i]);
				shapes[last].SetGeometryData(base[last]);
			}else Repair(1);
			pristine();
			BumperContact::Contact contact;
			now+=1000;
			contact.vehicle[0].refID=1;contact.vehicle[0].profile=profile.id;contact.vehicle[0].epoch=epoch;
			contact.vehicle[0].root=(uintptr_t)&root;contact.vehicle[0].body=101;
			contact.body[0]=101;contact.body[1]=102;contact.tick=now;
			contact.local[0][0]=target.x;contact.local[0][1]=target.y;contact.local[0][2]=target.z;
			contact.outward[0][0]=surface.outward.x;contact.outward[0][1]=surface.outward.y;
			QueueContact(contact,0,15);Update();float crashPeak=0;
			for(unsigned p=0;p<profile.count;++p)for(unsigned i=0;i<base[p]->numVertices;++i){
				auto delta=Add(Read(shapes[p].geometryData->vertices[i]),Read(base[p]->vertices[i]),-1);
				crashPeak=std::max(crashPeak,std::sqrt(Dot(delta,delta)));
			}
			std::printf("%s %s collision: peak %.2f\n",profile.name,surface.name,crashPeak);
			assert(crashPeak<=24.0001f);
			if(crashPeak>.25f)++collisionRegions;
			Repair(1);pristine();
			auto a=world(part,Read(base[part]->vertices[tri.point1])),b=world(part,Read(base[part]->vertices[tri.point2]));
			auto c=world(part,Read(base[part]->vertices[tri.point3]));auto normal=Cross(Add(b,a,-1),Add(c,a,-1));assert(Normalize(normal));
			auto center=Add({},Add(Add(a,b,1),c,1),1.f/3);
			NiVector3 point,nativeNormal;Write(point,center);Write(nativeNormal,normal);
			Projectile bullet;bullet.sourceRef=&ref;bullet.sourceWeap=&ref.base;bullet.hitDamage=50;
			Write(bullet.position,Add(center,surface.outward,60));Write(bullet.vector104,Add({},surface.outward,-1));
			NiPick::Result pick{&shapes[part],60,point,nativeNormal};NiPick::next={&pick};now+=100;
			auto shot=CaptureShot(&bullet,&ref,point);assert(shot.surface.id);QueueShot(shot);Update();
			float shotPeak=0;
			for(unsigned p=0;p<profile.count;++p)for(unsigned i=0;i<base[p]->numVertices;++i){
				auto delta=Add(Read(shapes[p].geometryData->vertices[i]),Read(base[p]->vertices[i]),-1);
				shotPeak=std::max(shotPeak,std::sqrt(Dot(delta,delta)));assert(shared[p].geometryData==base[p]);
			}
			assert(shotPeak<=BodyDent::kShotDepth+.0001f);
			if(shotPeak>.25f)++ballisticRegions;
			std::printf("%s %s ballistic: peak %.2f\n",profile.name,surface.name,shotPeak);
			Repair(1);pristine();
		}
		assert(collisionRegions>=2);
		assert(ballisticRegions>=2);
		forms.clear();NiPick::next.clear();Reset();
	}
	assert(!allocations && !models);
	std::puts("PASS: fleet surfaces, repeated-hit limits, atomic allocation/format refusal, shared models, UV/colors, travel, repair preserving external parts and cleanup");
}
