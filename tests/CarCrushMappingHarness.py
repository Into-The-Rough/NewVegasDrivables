"""Exercise production collision mapping with the SDK's actual transform copy."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]


def block(text, name):
    start = text.index(name)
    end = text.index('{', start) + 1
    depth = 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]


fixture = r'''
#include "dynamics/BodyDent.h"
#include "dynamics/HavokUnits.h"
#include <immintrin.h>
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>
#define __fastcall
using BodyDent::Vector;
using BodyDent::Add;
struct NiVector3 {
 float x=0,y=0,z=0;
 NiVector3()=default;
 NiVector3(float a,float b,float c):x(a),y(b),z(c){}
 explicit NiVector3(__m128 v){float a[4];_mm_storeu_ps(a,v);x=a[0];y=a[1];z=a[2];}
 __m128 PS()const{return _mm_set_ps(0,z,y,x);}
 operator float*(){return &x;}
};
struct NiMatrix33 {
 float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};
 operator float*()const{return const_cast<float*>(&cr[0][0]);}
 void FromEulerPRYInv(__m128);
 __m128 MultiplyVector(__m128 value)const{
  NiVector3 v(value);
  return _mm_set_ps(0,cr[2][0]*v.x+cr[2][1]*v.y+cr[2][2]*v.z,
   cr[1][0]*v.x+cr[1][1]*v.y+cr[1][2]*v.z,cr[0][0]*v.x+cr[0][1]*v.y+cr[0][2]*v.z);
 }
};
@transform@;
NiTransform& NiTransform::GetInverse(NiTransform& out){
 for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j)out.rotate.cr[i][j]=rotate.cr[j][i];
 out.scale=1/scale;
 NiVector3 p(out.rotate.MultiplyVector(translate.PS()));
 out.translate={-p.x*out.scale,-p.y*out.scale,-p.z*out.scale};
 return out;
}
struct NiNode {NiTransform m_transformWorld;};
struct hkVector4 {float x,y,z,w;hkVector4(float a=0,float b=0,float c=0,float d=0):x(a),y(b),z(c),w(d){}};
struct hkpRigidBody {NiMatrix33 rotate;NiVector3 position;};
struct Source {std::vector<NiVector3> vertices;};
struct Body {
 hkpRigidBody* body;Source* source;
 Vector mapping[4]{},up{};std::vector<Vector> rest;
};
namespace RagdollSpring {
 void ToWorld(hkVector4& out,const hkpRigidBody* body,const hkVector4& point){
  NiVector3 p(body->rotate.MultiplyVector(_mm_set_ps(0,point.z,point.y,point.x)));
  out={body->position.x+p.x,body->position.y+p.y,body->position.z+p.z,0};
 }
}
@functions@
int main(){
 Source source{{{-2,-1,0},{3,0,2},{1,4,-1},{0,0,0}}};
 hkpRigidBody rigid;rigid.position={8120,22100,620};
 NiNode root;root.m_transformWorld.translate={56800,154700,4330};
 Body body{&rigid,&source};
 for(float scale:{.5f,1.f,2.f})for(unsigned pose=0;pose<3;++pose){
  auto& world=root.m_transformWorld;world.scale=scale;
  world.rotate=NiMatrix33();rigid.rotate=NiMatrix33();
  if(pose){world.rotate.cr[0][0]=0;world.rotate.cr[0][1]=-1;world.rotate.cr[1][0]=1;world.rotate.cr[1][1]=0;}
  if(pose==2){rigid.rotate.cr[1][1]=0;rigid.rotate.cr[1][2]=-1;rigid.rotate.cr[2][1]=1;rigid.rotate.cr[2][2]=0;}
  unsigned char before[sizeof(NiTransform)];std::memcpy(before,&world,sizeof(before));
  if(!Map(body,root.m_transformWorld)){std::fprintf(stderr,"FAIL: valid collision mapping refused at scale %.1f pose %u\n",scale,pose);return 1;}
  assert(body.rest.size()==source.vertices.size());
  for(unsigned i=0;i<body.rest.size();++i){
   auto p=Add(Read(world.translate),Rotate(world.rotate,body.rest[i]),scale);
   const auto& v=source.vertices[i];hkVector4 expected(0,0,0,0);
   RagdollSpring::ToWorld(expected,&rigid,{v.x,v.y,v.z,0});
   assert(std::fabs(p.x-expected.x*HavokUnits::kGameUnitsPerPosition)<.05f);
   assert(std::fabs(p.y-expected.y*HavokUnits::kGameUnitsPerPosition)<.05f);
   assert(std::fabs(p.z-expected.z*HavokUnits::kGameUnitsPerPosition)<.01f);
  }
  auto up=Vector{};for(unsigned i=0;i<3;++i)up=Add(up,body.mapping[i+1],(&body.up.x)[i]);
  assert(std::fabs(up.x)<.001f && std::fabs(up.y)<.001f && std::fabs(up.z-1)<.001f);
  Vector again[4];assert(Mapping(body,root.m_transformWorld,again));
  assert(!std::memcmp(again,body.mapping,sizeof(again)));
  assert(!std::memcmp(before,&world,sizeof(before)));
 }
 for(float scale:{0.f,-1.f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}){
  root.m_transformWorld.scale=scale;Vector out[4];assert(!Mapping(body,root.m_transformWorld,out));
 }
 root.m_transformWorld.scale=1;source.vertices[0].x=std::numeric_limits<float>::quiet_NaN();
 assert(!Map(body,root.m_transformWorld));
 std::puts("PASS: collision mapping at three scales and orientations, world positions, compression axis, repeatability, source immutability and invalid data");
}
'''

source = (root / 'drivables/CarCrushCollisionMesh.cpp').read_text()
transform = block((root / 'internal/Ni_types.h').read_text(), 'struct NiTransform\n')
functions = '\n'.join(block(source, signature) for signature in [
    'static Vector Read(', 'static Vector Rotate(', 'static bool Mapping(', 'static bool Map('])
with TemporaryDirectory(prefix='crush-mapping-') as tmp:
    cpp = Path(tmp) / 'mapping.cpp'
    cpp.write_text(fixture.replace('@transform@', transform).replace('@functions@', functions))
    exe = Path(tmp) / 'mapping'
    subprocess.run(['g++', '-std=c++17', '-O1', '-ftrivial-auto-var-init=pattern',
                    '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-I', str(root),
                    str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
