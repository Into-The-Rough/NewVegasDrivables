#include <d3dx9.h>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <initializer_list>
#include "drivables/FoliageClipDevice.h"
#include "dynamics/FoliageCabin.h"
#include "drivables/RenderDevice.h"

static IDirect3DDevice9* device=nullptr;
void* Drivables::GetRenderDevice(){return device;}
void Log(const char* format,...){va_list args;va_start(args,format);vprintf(format,args);va_end(args);puts("");}
struct Vertex {float x,y,z;};
static Vertex vertices[]={{-.95f,-.95f,.5f},{-.95f,.95f,.5f},{.95f,-.95f,.5f},{.95f,.95f,.5f}};
static unsigned calls=0;
static bool Draw(void*){++calls;assert(SUCCEEDED(device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,vertices,sizeof(Vertex))));return true;}
static bool Cancel(void*){++calls;return false;}
static bool Nested(void*){
 DWORD before=0,after=0;device->GetRenderState(D3DRS_CLIPPLANEENABLE,&before);assert(before);
 auto child=[](void*){DWORD state=~0u;device->GetRenderState(D3DRS_CLIPPLANEENABLE,&state);assert(!state);return true;};
 Drivables::FoliageClip::DeviceApi::Unclipped(child,nullptr);
 device->GetRenderState(D3DRS_CLIPPLANEENABLE,&after);assert(before==after);return true;
}
int main(int argc,char** argv){
 using namespace Drivables::FoliageClip;
 assert(argc==3);
 auto library=LoadLibraryA(argv[1]);assert(library);
 auto create=(IDirect3D9*(WINAPI*)(UINT))GetProcAddress(library,"Direct3DCreate9");assert(create);
 auto api=create(D3D_SDK_VERSION);assert(api);
 auto window=CreateWindowExA(0,"STATIC","foliage clip offline validation",WS_OVERLAPPED,0,0,128,128,nullptr,nullptr,GetModuleHandleA(nullptr),nullptr);assert(window);
 D3DPRESENT_PARAMETERS present{};present.BackBufferWidth=present.BackBufferHeight=128;present.BackBufferFormat=D3DFMT_A8R8G8B8;
 present.BackBufferCount=1;present.SwapEffect=D3DSWAPEFFECT_DISCARD;present.hDeviceWindow=window;present.Windowed=TRUE;
 assert(SUCCEEDED(api->CreateDevice(D3DADAPTER_DEFAULT,D3DDEVTYPE_HAL,window,D3DCREATE_HARDWARE_VERTEXPROCESSING|D3DCREATE_FPU_PRESERVE,&present,&device)));
 assert(DeviceApi::Init());
 ID3DXBuffer* bytecode=nullptr;
 char vs[512];bool version3=!strcmp(argv[2],"vs_3_0");const char* output=version3?"o0":"oPos";
 sprintf_s(vs,"%s\ndcl_position v0\n%sdp4 %s.x,v0,c0\ndp4 %s.y,v0,c1\ndp4 %s.z,v0,c2\ndp4 %s.w,v0,c3\n",argv[2],version3?"dcl_position o0\n":"",output,output,output,output);
 assert(SUCCEEDED(D3DXAssembleShader(vs,(UINT)strlen(vs),nullptr,nullptr,0,&bytecode,nullptr)));
 IDirect3DVertexShader9* vertexShader=nullptr;assert(SUCCEEDED(device->CreateVertexShader((DWORD*)bytecode->GetBufferPointer(),&vertexShader)));bytecode->Release();
 const char* ps="ps_2_0\ndef c0,1,1,1,1\nmov oC0,c0\n";
 assert(SUCCEEDED(D3DXAssembleShader(ps,(UINT)strlen(ps),nullptr,nullptr,0,&bytecode,nullptr)));
 IDirect3DPixelShader9* pixelShader=nullptr;assert(SUCCEEDED(device->CreatePixelShader((DWORD*)bytecode->GetBufferPointer(),&pixelShader)));bytecode->Release();
 device->SetFVF(D3DFVF_XYZ);device->SetVertexShader(vertexShader);device->SetPixelShader(pixelShader);
 device->SetRenderState(D3DRS_ZENABLE,FALSE);device->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);device->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);
 device->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE);device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);
 IDirect3DSurface9* target=nullptr;IDirect3DSurface9* pixels=nullptr;
 assert(SUCCEEDED(device->GetRenderTarget(0,&target)));
 assert(SUCCEEDED(device->CreateOffscreenPlainSurface(128,128,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&pixels,nullptr)));
 float saved[6][4]{};for(unsigned i=0;i<6;++i){saved[i][i%3]=1;saved[i][3]=float(i);device->SetClipPlane(i,saved[i]);}
 unsigned checked=0;
 for(float angle:{0.f,.43f})for(bool reverse:{false,true})for(float offset:{0.f,10000.f})for(int cabinLevel:{0,20,50,120,135}){
  D3DXMATRIX vp,transposed;D3DXMatrixIdentity(&vp);
  if(reverse){vp._33=-1;vp._43=1;}
  D3DXMatrixTranspose(&transposed,&vp);device->SetVertexShaderConstantF(0,(float*)&transposed,4);
  float origin[3]={offset,offset,0};
  GrassMask::Volume volume{};float c=std::cos(angle),s=std::sin(angle);
  volume.inverse[0][0]=c;volume.inverse[0][1]=s;volume.inverse[0][3]=-offset*(c+s);
  volume.inverse[1][0]=-s;volume.inverse[1][1]=c;volume.inverse[1][3]=-offset*(c-s);
  volume.inverse[2][2]=1;
  volume.minimum[0]=-.4f;volume.maximum[0]=.4f;volume.minimum[1]=-.3f;volume.maximum[1]=.3f;
  volume.minimum[2]=.1f;volume.maximum[2]=.9f;
  auto box=FoliageClipMask::MakeBox(volume);
  if(cabinLevel){
   for(unsigned a=0;a<2;++a)for(unsigned j=0;j<4;++j)volume.inverse[a][j]*=150;
   volume.inverse[0][3]-=28.5f;volume.inverse[2][3]=cabinLevel-.5f;
   for(unsigned a=0;a<3;++a){volume.minimum[a]=FoliageCabin::kOldRusty.minimum[a];volume.maximum[a]=FoliageCabin::kOldRusty.maximum[a];}
   box=FoliageCabin::MakeBox(volume);
  }
  device->Clear(0,nullptr,D3DCLEAR_TARGET,0,1,0);assert(SUCCEEDED(device->BeginScene()));
  calls=0;assert(DeviceApi::Render((float*)&vp,origin,box,Draw,nullptr));assert(calls==6);
  assert(SUCCEEDED(device->EndScene()));
  DWORD enabled=~0u;device->GetRenderState(D3DRS_CLIPPLANEENABLE,&enabled);assert(!enabled);
  for(unsigned i=0;i<6;++i){float plane[4];device->GetClipPlane(i,plane);assert(!memcmp(saved[i],plane,sizeof(plane)));}
  assert(SUCCEEDED(device->GetRenderTargetData(target,pixels)));D3DLOCKED_RECT lock{};pixels->LockRect(&lock,nullptr,D3DLOCK_READONLY);
  for(unsigned y=10;y<118;++y)for(unsigned x=10;x<118;++x){
   float wx=2.f*x/128-1,wy=1-2.f*y/128;
   float lx=c*wx+s*wy,ly=-s*wx+c*wy;
   if(std::fabs(std::fabs(lx)-.4f)<.04f||std::fabs(std::fabs(ly)-.3f)<.04f)continue;
   bool inside=std::fabs(lx)<.4f&&std::fabs(ly)<.3f;
   if(cabinLevel){
    lx=150*lx-28.5f;ly=150*ly;
    float height=(cabinLevel-26.f)/98;
    float xmin=-122+22*height,xmax=65-37*height,halfWidth=57-10*height;
    if(std::fabs(lx-xmin)<6||std::fabs(lx-xmax)<6||std::fabs(std::fabs(ly)-halfWidth)<6)continue;
    inside=height>=0&&height<=1&&lx>xmin&&lx<xmax&&std::fabs(ly)<halfWidth;
   }
   DWORD pixel=((DWORD*)((char*)lock.pBits+y*lock.Pitch))[x]&0xFFFFFF;
   if(inside ? pixel!=0 : pixel!=0xFFFFFF){printf("mismatch angle %.2f reverse %u origin %.1f pixel %u/%u=%06X inside %u\n",angle,reverse,offset,x,y,pixel,inside);return 2;}
   ++checked;
  }
  pixels->UnlockRect();
  calls=0;assert(DeviceApi::Render((float*)&vp,origin,box,Cancel,nullptr));assert(calls==1);
  assert(DeviceApi::Render((float*)&vp,origin,box,Nested,nullptr));
  device->SetRenderState(D3DRS_CLIPPLANEENABLE,1);calls=0;
  assert(!DeviceApi::Render((float*)&vp,origin,box,Draw,nullptr)&&!calls);
  device->GetRenderState(D3DRS_CLIPPLANEENABLE,&enabled);assert(enabled==1);device->SetRenderState(D3DRS_CLIPPLANEENABLE,0);
 }
 pixels->Release();target->Release();device->SetVertexShader(nullptr);device->SetPixelShader(nullptr);vertexShader->Release();pixelShader->Release();
 device->Release();device=nullptr;api->Release();DestroyWindow(window);FreeLibrary(library);
 printf("PASS: %u GPU pixels, box and tapered cabin, floor/roof exclusion, normal/reversed depth, rotated overlap, render origin, cancellation, nested draw and clip-state restoration\n",checked);
}
