"""Replay narrow pressure on the installed sparse Buggy 736 collision faces."""
from pathlib import Path
import struct
import subprocess
import tempfile
root=Path(__file__).resolve().parents[1]
raw=(root/'mod/meshes/drivables/effects/carcrush/drv_buggy_736_onebody.ccollision').read_bytes()
head=struct.unpack_from('<I16HIII',raw,172)
nv,nt=head[-3:-1]
vertices=struct.unpack_from('<'+str(nv*3)+'f',raw,220)
triangles=struct.unpack_from('<'+str(nt*4)+'H',raw,220+nv*12)
fixture=r'''
#include "dynamics/CarCrushSurface.h"
#include "dynamics/HavokUnits.h"
#include <cassert>
#include <cstdio>
#include <vector>
using namespace CarCrushSurface;
const Vector vertices[]={VERTICES};
const unsigned triangles[][3]={TRIANGLES};
struct NiTransform {int rotate=0;Vector translate{};float scale=1;};
struct NiNode {NiTransform m_transformWorld;};
struct Triangle {unsigned index[3];};
struct Source {std::vector<Triangle> triangles;};
struct Body {Source* source=nullptr;std::vector<Vector> rest;Grid applied;bool seeded=false;};
struct State {bool prepared=true,healthy=true,surfaceReady=false;CarCrushSurface::Map surface;std::vector<Body> bodies;};
bool Healthy(const State& state,NiNode*){return state.healthy;}
Vector Read(Vector point){return point;}
Vector Rotate(int,Vector point){return point;}
PRODUCTION
int main(){
 Grid grid;grid.minimum={-180,-85,0};grid.maximum={155,85,140};
 Map map;
 for(auto& tri:triangles)Cover(map,grid,0,vertices[tri[0]],vertices[tri[1]],vertices[tri[2]]);
 unsigned best=0;float peak=-1;
 for(unsigned i=0;i<kCells;++i)if(map.cell[i].body!=kNoBody && map.cell[i].height>peak){best=i;peak=map.cell[i].height;}
 auto contact=CarCrushSurface::Point(map.cell[best],nullptr);
 Belt belt;belt.front={contact.x,contact.y+1,contact.z};belt.rear={contact.x,contact.y-1,contact.z};
 belt.halfWidth=20;belt.load=180000;belt.dt=1.f/60;
 Source source;for(auto& tri:triangles)source.triangles.push_back({{tri[0],tri[1],tri[2]}});
 State state;state.bodies.resize(1);state.bodies[0].source=&source;
 state.bodies[0].rest.assign(std::begin(vertices),std::end(vertices));NiNode root;
 Grid original=grid,corrected=grid;
 for(unsigned frame=0;frame<360;++frame){
  float oldWeights[kCells]{},weights[kCells]{};
  for(unsigned i=0;i<kCells;++i){
   auto& cell=map.cell[i];if(cell.body==kNoBody)continue;
   auto point=CarCrushSurface::Point(cell,&corrected);
   float weight=Weight(belt,point,grid.minimum.z,12);
   (void)weight;
   oldWeights[i]=Weight(belt,CarCrushSurface::Point(cell,nullptr),grid.minimum.z,12);
  }
  state.bodies[0].applied=corrected;state.bodies[0].seeded=true;
  AccumulatePressure(state,&root,root.m_transformWorld,corrected,belt,12,weights);
  Press(original,oldWeights,belt.load,belt.dt,120);
  for(unsigned i=0;i<kCells;++i)weights[i]+=oldWeights[i];
  Press(corrected,weights,belt.load,belt.dt,120);
  contact=CarCrushSurface::Point(map.cell[best],&corrected);
  belt.front.z=belt.rear.z=contact.z;
 }
 float oldHeight=CarCrushSurface::Point(map.cell[best],&original).z;
 float newHeight=CarCrushSurface::Point(map.cell[best],&corrected).z;
 std::printf("736 sparse roof: original %.2f, old pressure %.2f, transferred pressure %.2f\n",peak,oldHeight,newHeight);
 assert(oldHeight>peak*.8f && newHeight<peak*.5f && newHeight>=peak*.25f-.001f);
 state.healthy=false;float refused[kCells]{};AccumulatePressure(state,&root,root.m_transformWorld,corrected,belt,12,refused);
 for(float w:refused)assert(w==0);
 state.healthy=true;state.prepared=false;AccumulatePressure(state,&root,root.m_transformWorld,corrected,belt,12,refused);
 for(float w:refused)assert(w==0);
 float weights[kCells]{};Transfer(map.cell[best],grid,1,weights);float sum=0;for(float w:weights){assert(w>=0);sum+=w;}
 assert(std::fabs(sum-1)<.00001f);
 Grid empty;Map holes;Cover(holes,grid,0,{0,0,10},{1,0,10},{0,1,10});
 assert(holes.cell[0].body==kNoBody);
 for(auto& point:vertices){auto p=Deform(corrected,point);assert(p.z<=point.z+.001f && p.z>=point.z*.25f-.001f);}
 std::puts("PASS: real collision-face pressure, conserved weights, holes and thickness bounds");
}
'''
v=[]
for i in range(nv):
    v.append('{'+','.join(f'{vertices[i*3+j]:.9g}f*HavokUnits::kGameUnitsPerPosition' if '.' in f'{vertices[i*3+j]:.9g}' or 'e' in f'{vertices[i*3+j]:.9g}' else f'{vertices[i*3+j]:.1f}f*HavokUnits::kGameUnitsPerPosition' for j in range(3))+'}')
t=['{'+','.join(str(triangles[i*4+j]) for j in range(3))+'}' for i in range(nt)]
production=(root/'drivables/CarCrushCollisionMesh.cpp').read_text()
a=production.index('\tvoid AccumulatePressure(');b=production.index('\n\tbool Release(',a)
fixture=fixture.replace('PRODUCTION',production[a:b])
fixture=fixture.replace('VERTICES',','.join(v)).replace('TRIANGLES',','.join(t))
with tempfile.TemporaryDirectory(prefix='crush-surface-') as tmp:
    cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test';cpp.write_text(fixture)
    for flags in [['-O2'],['-O1','-g','-fsanitize=address,undefined','-no-pie']]:
        subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror',*flags,'-I',str(root),str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
