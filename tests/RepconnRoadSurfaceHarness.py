"""Compare production planned poses with the shipped arena collision triangles."""
from pathlib import Path
import re
import subprocess
import tempfile
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
from repconn_arena_geometry import Circuit, tile_files, tile_origin

import numpy as np
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
source = r'''
#include "dynamics/CarRaceNavigation.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace RaceCore;
int main(int argc,char**argv){
 assert(argc==2);FILE* file=fopen(argv[1],"r");assert(file);Track track;char line[512];unsigned expected=0;
 while(fgets(line,sizeof line,file)){
  if(sscanf(line,"track %u %f %f",&expected,&track.length,&track.halfWidth)==3)continue;
  Point p;float bank;
  if(sscanf(line,"point %f %f %f",&p.x,&p.y,&p.z)==3)track.points[track.count++]=p;
  if(sscanf(line,"bank %f",&bank)==1)track.bank[track.bankCount++]=bank;
 }
 fclose(file);assert(track.count==768&&track.bankCount==track.count);
 for(unsigned i=0;i<track.count;i+=8)for(float lane:{-245.f,0.f,245.f}){
  Car car;car.distance=(i+.5f)*track.length/track.count;car.lateral=lane;car.speed=5;
  auto sample=At(track,car.distance);float horizontal=std::hypot(sample.forward.x,sample.forward.y);
  car.p=sample.p+Point{sample.forward.y/horizontal,-sample.forward.x/horizontal,0}*lane;
  sample.lateral=lane*horizontal;car.p.z=RaceRoadSurface::Height(track,sample)+2;
  car.heading=std::atan2(sample.forward.x,sample.forward.y);car.wheelbase=120;car.steerLock=.5f;
  for(float target:{-245.f,245.f})for(bool reverse:{false,true}){
   auto path=CarRaceNavigation::Build(track,car,target,500,reverse,0,nullptr,2);
   for(unsigned n=1;n<=path.count;++n){
    const auto& pose=path.poses[n];if(std::fabs(pose.lateral)>280)continue;
    float axes[3][3];assert(RaceRoadSurface::Frame(track,pose,axes));
    for(unsigned a=0;a<3;++a)for(unsigned b=0;b<3;++b){
     float dot=0;for(unsigned k=0;k<3;++k)dot+=axes[a][k]*axes[b][k];assert(std::fabs(dot-(a==b?1:0))<.0001f);
    }
    printf("%.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f\n",pose.p.x,pose.p.y,pose.p.z,axes[2][0],axes[2][1],axes[2][2],pose.distance,pose.lateral);
   }
  }
 }
 Track flat;float untouched[3][3]={{42}};Car car;assert(!RaceRoadSurface::Frame(flat,car,untouched)&&untouched[0][0]==42);
}
'''
with tempfile.TemporaryDirectory(prefix='repconn-surface-') as tmp:
    cpp, exe = Path(tmp)/'test.cpp', Path(tmp)/'test'
    cpp.write_text(source)
    subprocess.run(['g++', '-std=c++17', '-O2', '-I'+str(ROOT), str(cpp), '-o', str(exe)], check=True)
    result = subprocess.check_output([str(exe), str(ROOT/'mod/config/drivables/races/repconn_arena.txt')], text=True)
poses = np.array([[float(v) for v in row.split()] for row in result.splitlines()])
scale = float(re.search(r'kGameUnitsPerPosition = ([\d.]+)f', (ROOT/'dynamics/HavokUnits.h').read_text())[1])
tri = []
tiles = tile_files(ROOT/'mod/meshes/drivables/repconn_arena')
assert len(tiles) == 16
for path, key in tiles:
    data = N.Data()
    with path.open('rb') as stream:
        data.read(stream)
    body = next(b for b in data.get_global_iterator() if isinstance(b, N.bhkRigidBody))
    mesh = body.shape.shape.data
    vertices = np.array([v.as_list() for v in mesh.vertices])*scale+tile_origin(key)
    tri.append(vertices[np.array([[t.triangle.v_1,t.triangle.v_2,t.triangle.v_3] for t in mesh.triangles])])
tri = np.concatenate(tri)
normals = np.cross(tri[:,1]-tri[:,0], tri[:,2]-tri[:,0])
normals /= np.linalg.norm(normals, axis=1)[:,None]
road = normals[:,2]>.8
tri, normals = tri[road], normals[road]
a, b, c = tri[:,0], tri[:,1]-tri[:,0], tri[:,2]-tri[:,0]
det = b[:,0]*c[:,1]-b[:,1]*c[:,0]
max_height, min_normal = 0., 1.
for pose in poses:
    d = pose[:2]-a[:,:2]
    u = (d[:,0]*c[:,1]-d[:,1]*c[:,0])/det
    v = (b[:,0]*d[:,1]-b[:,1]*d[:,0])/det
    candidates = np.flatnonzero((u>=-1e-5)&(v>=-1e-5)&(u+v<=1.00001))
    assert len(candidates), ('no road', pose)
    heights = a[candidates,2]+u[candidates]*b[candidates,2]+v[candidates]*c[candidates,2]
    nearest = np.argmin(abs(heights-(pose[2]-2)))
    error = abs(heights[nearest]-(pose[2]-2))
    agreement = normals[candidates[nearest]]@pose[3:6]
    max_height = max(max_height, error)
    if agreement < min_normal: worst = (pose, normals[candidates[nearest]])
    min_normal = min(min_normal, agreement)
assert max_height<3, max_height
#the 180-unit-wide collision strips have flat facets across a changing grade.
#compare the smooth road plane separately from individual triangle normals.
circuit = Circuit()
min_smooth = 1.
for pose in poses:
    distance, lateral = pose[6:]
    tangent = circuit.at(distance+1, lateral)-circuit.at(distance-1, lateral)
    across = circuit.at(distance, lateral+1)-circuit.at(distance, lateral-1)
    normal = np.cross(across, tangent)
    normal /= np.linalg.norm(normal)
    min_smooth = min(min_smooth, normal@pose[3:6])
assert min_smooth>.999, min_smooth
assert min_normal>np.cos(np.radians(10)), (min_normal, worst, max_height)
print(f'PASS {len(poses)} production poses against shipped collision: max height error {max_height:.3f}, min smooth/facet normal dot {min_smooth:.6f}/{min_normal:.6f}; both bridge levels, forward/reverse and lane changes')
