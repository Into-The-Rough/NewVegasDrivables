#pragma once
#include "dynamics/RaceCore.h"
namespace CycleTest {
using namespace RaceCore;
inline bool CycleBodiesSeparated(const Car& a,const Car& b){
 //project independently constructed rectangle corners onto the edges of both rectangles.
 Point corners[2][4];const Car* cars[2]={&a,&b};
 for(unsigned i=0;i<2;++i){auto& c=*cars[i];Point f{std::sin(c.heading),std::cos(c.heading),0},r{f.y,-f.x,0};
  unsigned k=0;for(float x:{-1.f,1.f})for(float y:{-1.f,1.f})corners[i][k++]=c.p+f*(x*c.halfLength)+r*(y*c.halfWidth);
 }
 for(unsigned i=0;i<2;++i)for(unsigned j:{1u,2u}){Point edge=corners[i][j]-corners[i][0],axis{edge.y,-edge.x,0};
  float lo[2]={1e30f,1e30f},hi[2]={-1e30f,-1e30f};
  for(unsigned a=0;a<2;++a)for(auto p:corners[a]){lo[a]=std::min(lo[a],Dot(p,axis));hi[a]=std::max(hi[a],Dot(p,axis));}
  if(hi[0]<lo[1] || hi[1]<lo[0])return true;
 }return false;
}
}
