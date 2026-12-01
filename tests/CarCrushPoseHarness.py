"""Run production render/pressure mapping on the wheelchair in fallen poses."""
from pathlib import Path
import io
import struct
import subprocess
import sys
import tempfile
import numpy as np

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / 'tools'))
from pyffi.formats.nif import NifFormat as N


def function(source, signature):
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


nif = N.Data()
nif.read(io.BytesIO((root / 'mod/meshes/drivables/wheelchair/wheelchair_onebody.nif').read_bytes()))
parts = [p for p in nif.get_global_iterator() if isinstance(p, N.NiTriBasedGeom)]
assert len(parts) == 7
asset = bytearray(struct.pack('<I', len(parts)))
for part in parts:
    points = np.array([list(p.as_list()) + [1] for p in part.data.vertices])
    points = (points @ np.array(part.get_transform(nif.roots[0]).as_list()))[:, :3]
    triangles = np.array(list(part.data.get_triangles()), dtype='<u2').reshape(-1)
    asset += struct.pack('<II', len(points), len(triangles))
    asset += points.astype('<f4').tobytes() + triangles.tobytes()

collision_asset = (root / 'mod/meshes/drivables/effects/carcrush/drv_wheelchair_onebody.ccollision').read_bytes()
collision_count = struct.unpack_from('<I16HIII', collision_asset, 172)[-3]
assert collision_count == 8
asset += struct.pack('<I', collision_count) + collision_asset[220:220 + collision_count * 12]

fixture = r'''
#include "dynamics/CarCrushField.h"
#include "dynamics/CarCrushSurface.h"
#include "dynamics/HavokUnits.h"
#include <immintrin.h>
#include <vector>
#include <cassert>
#include <cfloat>
#include <cstdio>
#include <fstream>
using UInt32=unsigned;
using Vector=CarCrushMesh::Vector;
using CarCrushMesh::Add;
#define __fastcall
struct NiVector3 {
 float x=0,y=0,z=0;
 NiVector3()=default; NiVector3(float a,float b,float c):x(a),y(b),z(c){}
 explicit NiVector3(__m128 p){float v[4];_mm_storeu_ps(v,p);x=v[0];y=v[1];z=v[2];}
 __m128 PS()const{return _mm_set_ps(0,z,y,x);}
 operator float*(){return &x;}
};
struct NiMatrix33 {
 float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};
 NiMatrix33()=default;
 NiMatrix33(float a,float b,float c,float d,float e,float f,float g,float h,float i):cr{{a,b,c},{d,e,f},{g,h,i}}{}
 operator float*()const{return const_cast<float*>(&cr[0][0]);}
 void FromEulerPRYInv(__m128);
 __m128 MultiplyVector(__m128 p)const{NiVector3 v(p);return _mm_set_ps(0,
  cr[2][0]*v.x+cr[2][1]*v.y+cr[2][2]*v.z,cr[1][0]*v.x+cr[1][1]*v.y+cr[1][2]*v.z,
  cr[0][0]*v.x+cr[0][1]*v.y+cr[0][2]*v.z);}
};
@TRANSFORM@;
NiTransform& NiTransform::GetInverse(NiTransform& out){
 for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j)out.rotate.cr[i][j]=rotate.cr[j][i];
 out.scale=1/scale;NiVector3 p(out.rotate.MultiplyVector(translate.PS()));
 out.translate={-p.x*out.scale,-p.y*out.scale,-p.z*out.scale};return out;
}
struct NiNode {NiTransform m_transformWorld;void UpdateUpwardPass(){}};
struct Shape:NiNode {void UpdateWorldBound(){}};
struct NiGeometryData {enum {eDirty_Vertices=1,eDirty_Normals=2};};
struct Geometry {
 unsigned numVertices=0;NiVector3* vertices=nullptr;NiVector3* normals=nullptr;
 struct {float radius=0;} bounds;
 void CalculateNormals(){} void MarkAsChanged(unsigned){}
};
constexpr unsigned kNBT=0x1000;
struct View {
 struct {unsigned numVertices=0,numStrips=0,pointCount=0,dataFlags=0;} header;
 NiVector3* positions=nullptr;NiVector3* shading=nullptr;unsigned short* points=nullptr;unsigned short* lengths=nullptr;
};
struct Asset {std::vector<View> shapes;};
struct Part {
 unsigned assetIndex=0,moved=0,sampleVertex=0;Shape* shape=nullptr;Geometry* original=nullptr;Geometry* current=nullptr;
 std::vector<Vector> rest;Vector axes[3]{};float units=1;
};
namespace CarCrushCollision {
 struct State {};
 bool Healthy(const State&,NiNode*){return true;}
 void AccumulatePressure(State&,NiNode*,NiTransform&,const CarCrushField::Grid&,
  const CarCrushField::Belt&,float,float (&)[CarCrushField::kCells]){}
}
struct State {
 unsigned id=7,count=0;NiNode* root=nullptr;NiTransform frame;Asset* asset=nullptr;
 std::vector<Part> parts;CarCrushField::Grid field;CarCrushCollision::State* collision=nullptr;
 bool drivable=true,pressed=true,dirty=false;float nudge=0,redrawWait=0,contactLogWait=0,missLogWait=0;
};
struct {float carCrushContactSlack=12,carCrushRate=120;} s_cfgGlobal;
void Log(const char*,...){}
@RENDER@
namespace Collision {
struct hkVector4 {float x,y,z,w;hkVector4(float a=0,float b=0,float c=0,float d=0):x(a),y(b),z(c),w(d){}};
struct hkpRigidBody {NiTransform world;};
struct Source {std::vector<NiVector3> vertices;};
struct Body {hkpRigidBody* body;Source* source;Vector mapping[4]{},up{};std::vector<Vector> rest;};
namespace RagdollSpring {
 void ToWorld(hkVector4& out,const hkpRigidBody* body,const hkVector4& p){
  auto v=Transform(body->world,{p.x,p.y,p.z});out={v.x,v.y,v.z,0};
 }
}
@COLLISION@
}
int main(int argc,char** argv){
 assert(argc==2);std::ifstream file(argv[1],std::ios::binary);
 auto read=[&](void* p,unsigned bytes){assert(file.read((char*)p,bytes));};
 unsigned count;read(&count,4);Asset asset;asset.shapes.resize(count);
 std::vector<std::vector<NiVector3>> original(count),current(count),normal(count);
 std::vector<std::vector<unsigned short>> triangles(count);
 std::vector<Shape> shapes(count);std::vector<Geometry> old(count),next(count);
 for(unsigned i=0;i<count;++i){
  auto& view=asset.shapes[i];read(&view.header.numVertices,4);read(&view.header.pointCount,4);
  auto nv=view.header.numVertices;original[i].resize(nv);current[i].resize(nv);normal[i].assign(nv,{0,0,1});
  triangles[i].resize(view.header.pointCount);read(original[i].data(),nv*12);read(triangles[i].data(),view.header.pointCount*2);
  view.positions=original[i].data();view.shading=normal[i].data();view.points=triangles[i].data();
  old[i]={nv,original[i].data(),normal[i].data()};next[i]={nv,current[i].data(),normal[i].data()};
 }
 unsigned collisionCount;read(&collisionCount,4);std::vector<NiVector3> collisionVertices(collisionCount);
 read(collisionVertices.data(),collisionCount*12);
 for(float scale:{.5f,1.f,2.f})for(unsigned pose=0;pose<4;++pose){
  NiNode node;auto& world=node.m_transformWorld;world.translate={54700,153000,4380};world.scale=scale;
  if(pose==1)world.rotate=NiMatrix33(0,0,1,0,1,0,-1,0,0);
  if(pose==2)world.rotate=NiMatrix33(1,0,0,0,0,-1,0,1,0);
  if(pose==3)world.rotate=NiMatrix33(-1,0,0,0,1,0,0,0,-1);
  State state;state.root=&node;state.asset=&asset;state.count=count;state.parts.resize(count);
  CarCrushCollision::State collision;state.collision=&collision;
  for(unsigned i=0;i<count;++i){
   shapes[i].m_transformWorld=world;shapes[i].m_transformWorld.scale=scale;
   state.parts[i].assetIndex=i;state.parts[i].shape=&shapes[i];state.parts[i].original=&old[i];state.parts[i].current=&next[i];
  }
  assert(InitialiseField(state) && FieldIntact(state));
  for(unsigned i=0;i<count;++i)for(unsigned v=0;v<old[i].numVertices;++v){
   auto a=Transform(world,Read(old[i].vertices[v])),b=Transform(state.frame,state.parts[i].rest[v]);
   assert(std::fabs(a.x-b.x)<.05f && std::fabs(a.y-b.y)<.05f && std::fabs(a.z-b.z)<.005f);
  }
  auto low=Transform(state.frame,state.field.minimum),high=Transform(state.frame,state.field.maximum);
  CarCrushField::Belt belt;belt.vehicle=8;belt.owner[0]=7;belt.contactOnly=true;
  belt.rear={low.x,(low.y+high.y)*.5f,low.z};belt.front={high.x,(low.y+high.y)*.5f,low.z};
  belt.halfWidth=1000;belt.load=400000;belt.dt=1.f/60;
  Press(state,&belt,1);assert(state.dirty);
  for(auto& amount:state.field.amount)amount=.5f;
  assert(Deform(state));float drop=0;
  for(unsigned i=0;i<count;++i)for(unsigned v=0;v<old[i].numVertices;++v){
   auto a=Transform(world,Read(old[i].vertices[v])),b=Transform(world,Read(next[i].vertices[v]));
   assert(std::fabs(a.x-b.x)<.05f && std::fabs(a.y-b.y)<.05f);
   assert(std::fabs(b.z-(low.z+(a.z-low.z)*.5f))<.01f);
   drop=std::max(drop,a.z-b.z);
  }
  assert(drop>1);
  Collision::hkpRigidBody body;body.world=world;body.world.scale=1;
  body.world.translate={world.translate.x/HavokUnits::kGameUnitsPerPosition,world.translate.y/HavokUnits::kGameUnitsPerPosition,world.translate.z/HavokUnits::kGameUnitsPerPosition};
  Collision::Source source;for(auto p:collisionVertices)source.vertices.push_back({p.x*scale,p.y*scale,p.z*scale});
  Collision::Body part{&body,&source};assert(Collision::Map(part,state.frame));
  for(unsigned v=0;v<part.rest.size();++v){
   float delta=CarCrushField::Deform(state.field,part.rest[v]).z-part.rest[v].z;
   auto p=Add(Read(source.vertices[v]),part.up,delta);
   auto physical=Transform(body.world,p);physical=Add({},physical,HavokUnits::kGameUnitsPerPosition);
   auto before=Transform(body.world,Read(source.vertices[v]));before=Add({},before,HavokUnits::kGameUnitsPerPosition);
   assert(std::fabs(physical.x-before.x)<.06f && std::fabs(physical.y-before.y)<.06f);
   assert(std::fabs(physical.z-(low.z+(before.z-low.z)*.5f))<.01f);
  }
  shapes[0].m_transformWorld.translate.x+=2;assert(!FieldIntact(state));
  std::printf("PASS wheelchair pose %u scale %.1f: seven render parts and collision descend vertically; max drop %.2f\n",pose,scale,drop);
 }
}
'''
render = (root / 'drivables/CarCrush.cpp').read_text()
collision = (root / 'drivables/CarCrushCollisionMesh.cpp').read_text()
fixture = fixture.replace('@TRANSFORM@', function((root / 'internal/Ni_types.h').read_text(), 'struct NiTransform\n'))
fixture = fixture.replace('@RENDER@', '\n'.join(function(render, x) for x in (
    'static CarCrushMesh::Vector Read(', 'static CarCrushMesh::Vector Rotate(', 'static CarCrushMesh::Vector Transform(',
    'static bool FieldIntact(', 'static bool InitialiseField(', 'static bool Deform(', 'static void Press(')))
fixture = fixture.replace('@COLLISION@', '\n'.join(function(collision, x) for x in ('static bool Mapping(', 'static bool Map(')))
with tempfile.TemporaryDirectory(prefix='crush-pose-') as tmp:
    tmp = Path(tmp)
    cpp = tmp / 'pose.cpp'; cpp.write_text(fixture)
    data = tmp / 'wheelchair.bin'; data.write_bytes(asset)
    exe = tmp / 'pose'
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-no-pie']):
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe), str(data)], check=True)
