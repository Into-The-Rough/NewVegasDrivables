#include "dynamics/TreeBendShader.h"
#include "dynamics/CreosoteBend.h"
#include <array>
#include <map>
#include <cassert>
#include <fstream>
#include <iostream>
#include <cmath>

using Vec=std::array<float,4>;
struct Machine {
 std::map<std::string,Vec> regs;
 Vec Read(std::string s) {
  bool negative=s[0]=='-'; if(negative)s.erase(0,1);
  auto dot=s.find('.');auto name=s.substr(0,dot);
  auto value=regs.at(name);
  if(dot!=s.npos) {
   auto swizzle=s.substr(dot+1);if(swizzle.size()==1)swizzle=std::string(4,swizzle[0]);
   Vec copy=value;for(unsigned i=0;i<4;++i)value[i]=copy[std::string("xyzw").find(swizzle[i])];
  }
  if(negative)for(auto& v:value)v=-v;
  return value;
 }
 void Execute(const std::string& code) {
  std::istringstream stream(code);std::string line;
  while(std::getline(stream,line)) {
   for(auto& c:line)if(c==',')c=' ';
   std::istringstream instruction(line);std::string op,dst,a,b,c;
   instruction>>op>>dst>>a>>b>>c;if(op.empty())continue;
   auto x=Read(a);Vec y{},z{},out{};if(!b.empty())y=Read(b);if(!c.empty())z=Read(c);
   for(unsigned i=0;i<4;++i) {
    if(op=="mov")out[i]=x[i];
    else if(op=="add")out[i]=x[i]+y[i];
    else if(op=="mul")out[i]=x[i]*y[i];
    else if(op=="mad")out[i]=x[i]*y[i]+z[i];
    else if(op=="rcp")out[i]=1/x[0];
    else if(op=="rsq")out[i]=1/std::sqrt(std::fabs(x[0]));
    else if(op=="max")out[i]=std::max(x[i],y[i]);
    else if(op=="slt")out[i]=x[i]<y[i]?1:0;
    else if(op=="sge")out[i]=x[i]>=y[i]?1:0;
    else if(op=="dp3")out[i]=x[0]*y[0]+x[1]*y[1]+x[2]*y[2];
    else {std::cerr<<op;assert(false);}
   }
   auto dot=dst.find('.');auto name=dst.substr(0,dot);
   auto mask=dot==dst.npos?std::string("xyzw"):dst.substr(dot+1);
   for(char component:mask) {auto i=std::string("xyzw").find(component);regs[name][i]=out[i];}
  }
 }
};
static void Close(float a,float b,float tolerance=.0001f){assert(std::isfinite(a)&&std::isfinite(b));if(std::fabs(a-b)>tolerance*(1+std::fabs(b))){std::cerr<<a<<" != "<<b<<'\n';assert(false);}}
static void Math() {
 using namespace CreosoteBend;
 unsigned count=0;
 for(float pressure:{0.f,.01f,.25f,.75f,1.f})for(float h:{-60.f,0.f,.01f,5.f,30.f,120.f,400.f})
 for(float x:{-100.f,0.f,50.f})for(float angle:{0.f,.7f,2.2f,4.f}) {
  Vector p{x,-30,h},dir{std::cos(angle),std::sin(angle),0};
  auto normal=Normalize({.2f,.7f,-.5f}),tangent=Normalize(Cross(normal,{1,0,0}));
  Machine m;
  m.regs={{"r0",{p.x,p.y,p.z,1}},{"v3",{normal.x,normal.y,normal.z,0}},
   {"v1",{tangent.x,tangent.y,tangent.z,0}},{"c90",{pressure,dir.x,dir.y,0}},
   {"c91",{.08f,.2f,24,.7f}},{"c92",{0,1,0,0}}};
  m.Execute(TreeBendShader::Bend("r0",true)+TreeBendShader::Normal("v3")+TreeBendShader::Tangent("v1","r7"));
  auto expected=Evaluate(p,pressure,dir);auto n=Normal(expected,normal),t=Normalize(Tangent(expected,tangent));
  for(unsigned i=0;i<3;++i){Close(m.regs["r0"][i],(&expected.position.x)[i]);Close(m.regs["r6"][i],(&n.x)[i]);Close(m.regs["r7"][i],(&t.x)[i]);}
  Close(m.regs["r0"][3],1);
  if(pressure==0||h<=0)for(unsigned i=0;i<3;++i)Close(m.regs["r0"][i],(&p.x)[i]);
  auto& vn=m.regs["r6"];auto& vt=m.regs["r7"];Close(vn[0]*vt[0]+vn[1]*vt[1]+vn[2]*vt[2],0);
  auto radius=std::sqrt(x*x+900+h*h);auto& bent=m.regs["r0"];
  assert(bent[0]*bent[0]+bent[1]*bent[1]+bent[2]*bent[2]<=9*radius*radius+1);
  ++count;
 }
 std::cout<<"PASS: "<<count<<" shader instruction cases match CPU positions and transported frames\n";
}
static void ClipPosition() {
 const std::string source=
  "    vs_2_0\n"
  "    dcl_tangent v1\n    dcl_binormal v2\n    dcl_normal v3\n"
  "    mov r8, v5\n    mov r0, v0\n    mov r1, v0\n"
  "    mad r0, r0, v4.x, r1\n"
  "    mov oT0, r8\n    mov oT1, v1\n    mov oT2, v2\n    mov oT3, v3\n";
 std::string output;
 assert(TreeBendShader::Patch(source,false,output));
 //clip coordinates must survive the bend and transported tangent frame
 for(float pressure:{0.f,.5f,1.f}) {
  Machine m;
  m.regs={{"v0",{20,30,40,1}},{"v1",{1,0,0,0}},{"v2",{0,1,0,0}},{"v3",{0,0,1,0}},
   {"v4",{0,0,0,0}},{"v5",{100,200,300,400}},{"c90",{pressure,1,0,0}},
   {"c91",{.08f,.2f,24,.7f}},{"c92",{0,1,0,0}}};
  m.Execute(output.substr(output.find("    mov")));
  for(unsigned i=0;i<4;++i)Close(m.regs["oT0"][i],m.regs["v5"][i]);
  if(pressure==0)for(unsigned j=1;j<4;++j)for(unsigned i=0;i<3;++i)
   Close(m.regs["oT"+std::to_string(j)][i],m.regs["v"+std::to_string(j)][i]);
 }
 //do not overwrite a live register when the shader has no space for the clip value
 assert(!TreeBendShader::Patch(source+"    mov r2, v0\n    mov r3, v0\n    mov r4, v0\n    mov r5, v0\n",false,output));
 puts("PASS: fog clip position survives bending and normal/tangent transport");
}
int main(int argc,char** argv) {
 if(argc==1){Math();ClipPosition();return 0;}
 std::ifstream input(argv[1]);std::string text((std::istreambuf_iterator<char>(input)),{}),out;
 bool leaf=std::string(argv[1]).find("STLEAF")!=std::string::npos;
 if(!TreeBendShader::Patch(text,leaf,out))return 2;
 std::string ignored;
 assert(!TreeBendShader::Patch(text+"\n    mov r6, c0\n",leaf,ignored));
 assert(!TreeBendShader::Patch(text+"\n    mov r1, c90\n",leaf,ignored));
 assert(!TreeBendShader::Patch(text+"\n    dp4 r1, c89[a0.x], v0\n",leaf,ignored));
 assert(!TreeBendShader::Patch(out,leaf,ignored));
 std::cout<<out;
}
