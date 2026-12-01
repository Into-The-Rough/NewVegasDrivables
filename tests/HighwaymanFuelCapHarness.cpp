#define main BodyDeformationRegressionMain
#include "BodyDeformationHarness.cpp"
#undef main
#include <array>

int main(int argc,char** argv)
{
	assert(argc==2);
	using namespace Drivables::BodyDeformation;
	namespace Cap=Drivables::HighwaymanFuelCap;
	auto profile=BodyDent::GetProfile(Cap::kProfile);
	{
		NiNode root,reloaded;
		std::array<NiTriShape,BodyDent::kMaxParts> shapes;
		NiTriShapeData* original[BodyDent::kMaxParts]{};
		for(unsigned part=0;part<profile->count;++part) {
			std::string stem=std::string(argv[1])+"/highwayman-"+std::to_string(part);
			std::ifstream input(stem+".bin",std::ios::binary);unsigned n=0,t=0;NiBound bound;
			input.read((char*)&n,4);input.read((char*)&t,4);input.read((char*)&bound,sizeof(bound));
			assert(n==profile->parts[part].vertices && t==profile->parts[part].triangles);
			auto data=NiTriShapeData::Create(n,Ni_Alloc<NiVector3>(n),Ni_Alloc<NiVector3>(n*3),
				nullptr,Ni_Alloc<NiPoint2>(n),t,Ni_Alloc<NiTriangle>(t),1,0x1000);
			data->bounds=bound;
			input.read((char*)data->vertices,n*sizeof(NiVector3));input.read((char*)data->normals,n*3*sizeof(NiVector3));
			input.read((char*)data->triangles,t*sizeof(NiTriangle));assert(input);
			for(unsigned i=0;i<n;++i) data->uvCoords[i]={(float)i/n,.25f+(float)i/(2*n)};
			std::ifstream pose(stem+".pose",std::ios::binary);
			pose.read((char*)&shapes[part].m_transformWorld,sizeof(NiTransform));assert(pose);
			shapes[part].SetGeometryData(data);original[part]=data;
			root.parts[profile->parts[part].name]=&shapes[part];
		}
		TESObjectREFR ref;ref.refID=1;ref.root=&root;ref.profile=Cap::kProfile;forms[1]=&ref;
		NiPick::expectedRoot=&root;
		Projectile bullet;bullet.sourceRef=&ref;bullet.sourceWeap=&ref.base;bullet.hitDamage=50;
		NiVector3 cap{-107.49718f,78.20629f,57.20057f};
		bullet.position={cap.x,cap.y+100,cap.z};bullet.vector104={0,-1,0};
		auto& paint=Cap::kCaps[0];auto& coating=Cap::kCaps[1];
		NiPick::Result body{&shapes[0],96,cap,{0,1,0},{paint.u,paint.v}};
		NiPick::Result dirt{&shapes[4],95.8f,cap,{0,1,0},{coating.u,coating.v}};
		NiAVObject wheel;
		NiPick::Result blocker{&wheel,90,cap,{0,1,0},{paint.u,paint.v}};
		auto capture=[&](){return CaptureShot(&bullet,&ref,body.intersect);};
		NiPick::next={&body};auto shot=capture();
		assert(shot.fuelCap && ResolveFuelCapShot(shot)==&ref);
		NiPick::next={&body,&dirt};shot=capture();
		assert(shot.fuelCap && shot.surface.shape==(UInt32)&shapes[4] && ResolveFuelCapShot(shot)==&ref);
		NiPick::next={&dirt,&body};assert(capture().fuelCap);
		NiPick::next={&body,&dirt,&blocker};assert(!capture().surface.id);
		NiPick::next={&blocker,&dirt,&body};assert(!capture().surface.id);
		NiPick::next={&body};
		body.uvCoords.x+=2*paint.radius;assert(!capture().fuelCap);body.uvCoords.x=paint.u;
		body.uvCoords={coating.u,coating.v};assert(!capture().fuelCap);body.uvCoords={paint.u,paint.v};
		body.uvCoords.y=std::numeric_limits<float>::quiet_NaN();assert(!capture().fuelCap);body.uvCoords.y=paint.v;
		body.intersect.y=-cap.y;bullet.position.y=body.intersect.y+100;assert(!capture().fuelCap);
		body.intersect=cap;bullet.position.y=cap.y+100;
		auto uv=original[0]->uvCoords;original[0]->uvCoords=nullptr;assert(!capture().fuelCap);original[0]->uvCoords=uv;
		original[0]->dataFlags=0;assert(!capture().fuelCap);original[0]->dataFlags=0x1001;
		--original[0]->numVertices;assert(!capture().fuelCap);++original[0]->numVertices;
		ref.profile=0xB10;assert(!capture().fuelCap);ref.profile=Cap::kProfile;
		shot=capture();
		ref.disabled=true;assert(!ResolveFuelCapShot(shot));ref.disabled=false;
		ref.deleted=true;assert(!ResolveFuelCapShot(shot));ref.deleted=false;
		ref.reference=false;assert(!ResolveFuelCapShot(shot));ref.reference=true;
		ref.hull=false;assert(!ResolveFuelCapShot(shot));ref.hull=true;
		ref.profile=0xB10;assert(!ResolveFuelCapShot(shot));ref.profile=Cap::kProfile;
		ref.base.refID=2;assert(!ResolveFuelCapShot(shot));ref.base.refID=0;
		ref.root=&reloaded;assert(!ResolveFuelCapShot(shot));ref.root=&root;
		root.parts[Cap::kShape]=&shapes[1];assert(!ResolveFuelCapShot(shot));root.parts[Cap::kShape]=&shapes[0];
		original[0]->uvCoords=nullptr;assert(!ResolveFuelCapShot(shot));original[0]->uvCoords=uv;
		TESObjectREFR recycled=ref;forms[1]=&recycled;assert(!ResolveFuelCapShot(shot));forms[1]=&ref;
		now+=BumperContact::kMaxAgeMs+1;assert(!ResolveFuelCapShot(shot));
		shot=capture();Reset();assert(!ResolveFuelCapShot(shot));
		shot=capture();QueueShot(shot);Update();
		assert(shapes[0].geometryData!=original[0]);
		assert(!memcmp(shapes[0].geometryData->uvCoords,original[0]->uvCoords,original[0]->numVertices*sizeof(NiPoint2)));
		body.intersect.y-=20;assert(capture().fuelCap);
		float rotation[3][3]={{0,-1,0},{0,0,-1},{1,0,0}};
		memcpy(root.m_transformWorld.rotate.cr,rotation,sizeof(rotation));
		root.m_transformWorld.translate={1000,2000,300};root.m_transformWorld.scale=2;
		body.intersect={1000-2*(cap.y-20),2000-2*cap.z,300+2*cap.x};body.normal={-1,0,0};
		bullet.position={body.intersect.x-100,body.intersect.y,body.intersect.z};bullet.vector104={1,0,0};
		shot=capture();assert(shot.fuelCap && ResolveFuelCapShot(shot)==&ref);
		assert(std::fabs(shot.surface.point.y-(cap.y-20))<.001f);
		Repair(1);forms.clear();NiPick::next.clear();Reset();
	}
	assert(!allocations && !models);
	puts("PASS production cap capture: clean/dirt UV, blockers/order, outside/NaN/opposite side, UV/layout refusal, profile gates, deleted/disabled/recycled/base/root/shape/expiry/reset rejection, actual dent UV preservation and rotated/scaled displaced cap");
}
