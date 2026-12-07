"""The results podium: the board's top three, a face where a driver could be photographed and a placard where not."""
from pathlib import Path
import re
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[1]
def flat(path):return re.sub(r'\s+','',(ROOT/path).read_text())
source=r'''
#include "dynamics/RaceCore.h"
#include "drivables/RacePodiumPolicy.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>
using namespace Drivables::RacePodiumPolicy;
static float Dot(const Vec& a,const Vec& b){return a.x*b.x+a.y*b.y+a.z*b.z;}
int main(){
 //the podium is the board's order: finish time, then entry order, and a DNF is on neither
 struct Entry{unsigned driver;const char* name;bool finished,dnf,remote;float time;};
 Entry field[]={{0,"You",true,false,false,95.5f},{0x101,"Pete",true,false,false,90.25f},{0x102,"Sunny",false,true,false,0},
  {0x103,"Chet",true,false,true,90.25f},{0x104,"Trudy",true,false,false,120},{0x105,"Boone",false,false,false,0}};
 const unsigned count=sizeof field/sizeof*field;
 Field f;
 RaceCore::Track track;RaceCore::Progress progress[8];unsigned order[8];
 for(unsigned i=0;i<count;++i){
  f.Offer(field[i].driver,field[i].name,!i,field[i].finished&&!field[i].dnf,field[i].remote,field[i].time);
  progress[i].finished=field[i].finished;progress[i].dnf=field[i].dnf;progress[i].finishTime=field[i].time;order[i]=i;
 }
 std::sort(order,order+count,[&](unsigned a,unsigned b){double x=RaceCore::Score(track,progress[a]),y=RaceCore::Score(track,progress[b]);return x==y?a<b:x>y;});
 Finisher podium[kPlaces];
 assert(f.Podium(podium)==3);
 for(unsigned place=0;place<kPlaces;++place)assert(!strcmp(podium[place].name,field[order[place]].name));
 assert(!strcmp(podium[0].name,"Pete")&&podium[0].driver==0x101&&!podium[0].player);
 //a racer carried on away from the player has a place and no body, the player is found by the flag and not by a ref
 assert(!strcmp(podium[1].name,"Chet")&&podium[1].driver==0&&!podium[1].player);
 assert(!strcmp(podium[2].name,"You")&&podium[2].driver==0&&podium[2].player);
 //fewer than three finishers leave the later places empty
 Field two;two.Offer(1,"A",false,true,false,10);two.Offer(2,"B",false,false,false,5);two.Offer(3,"C",false,true,false,std::numeric_limits<float>::quiet_NaN());
 assert(two.Podium(podium)==1&&podium[0].driver==1);
 Field none;assert(!none.Podium(podium));
 //the field never outgrows its rows and a long name is cut, not run over
 Field full;for(unsigned i=0;i<20;++i)full.Offer(i+1,"0123456789012345678901234567890123456789012345678901234567890123456789",false,true,false,(float)i);
 assert(full.count==kField&&full.Podium(podium)==3&&podium[0].driver==1&&strlen(podium[0].name)==kNameSize-1);
 full.Clear();assert(!full.Podium(podium));

 //winner in the middle and largest, second on its left, third on its right, standing on one line inside the board
 Spot first=Place(0),second=Place(1),third=Place(2);
 assert(std::fabs(first.x+first.size*.5f-kBoardWidth*.5f)<.01f);
 assert(first.size>second.size&&second.size==third.size);
 assert(second.x+second.size<first.x&&first.x+first.size<third.x);
 assert(std::fabs((kBoardWidth-(third.x+third.size))-second.x)<.01f&&second.x>kNameWidth*.5f-second.size*.5f);
 assert(first.y+first.size==second.y+second.size&&second.y+second.size==third.y+third.size&&first.y>=kTilePad);
 //the names and places fit under the portraits, and the strip with the board fits the canvas
 assert(first.y+first.size+kNameGap+kNameLine+17<=kStripHeight);
 assert(kStripHeight+kStripGap+kBoardHeight<=kCanvasHeight);
 assert(BoardDrop(false)==0&&BoardDrop(true)==(kStripHeight+kStripGap)*.5f);

 //a driver facing north with the head at the origin: the camera stands in front of the face and looks back at it
 Vec head={100,200,115},left={86,200,106},right={114,200,106};
 Shot shot;
 assert(Frame(head,left,right,true,0,shot));
 float distance=kFrameHalf/kHalfTan;
 assert(std::fabs(shot.eye.x-100)<.01f&&std::fabs(shot.eye.y-(200+kFaceForward+distance))<.01f&&std::fabs(shot.eye.z-(115+kFaceUp))<.01f);
 assert(std::fabs(shot.direction.y+1)<1e-5f&&shot.direction.z==0&&shot.up.z==1);
 //right is direction cross up, and as in any photograph the subject's left hand is on the picture's right
 Vec cross={shot.direction.y*shot.up.z-shot.direction.z*shot.up.y,shot.direction.z*shot.up.x-shot.direction.x*shot.up.z,shot.direction.x*shot.up.y-shot.direction.y*shot.up.x};
 assert(std::fabs(cross.x-shot.right.x)<1e-5f&&std::fabs(cross.y-shot.right.y)<1e-5f&&std::fabs(cross.z-shot.right.z)<1e-5f);
 Vec toLeft={left.x-shot.eye.x,left.y-shot.eye.y,left.z-shot.eye.z};assert(Dot(toLeft,shot.right)>0);
 //the frame holds the head and both shoulders, the planes keep the face and drop what is a forearm's length in front of it
 for(const Vec* point:{&head,&left,&right}){
  Vec to={point->x-shot.eye.x,point->y-shot.eye.y,point->z-shot.eye.z};
  float depth=Dot(to,shot.direction);
  assert(depth>shot.nearPlane&&depth<shot.farPlane);
  assert(std::fabs(Dot(to,shot.right))<depth*shot.halfTan&&std::fabs(Dot(to,shot.up))<depth*shot.halfTan);
 }
 Vec nose={100,212,121},wheel={100,200+kFaceForward+kNearReach+4,100},wall={100,200+kFaceForward-kFarReach-4,115};
 auto depth=[&](const Vec& p){Vec to={p.x-shot.eye.x,p.y-shot.eye.y,p.z-shot.eye.z};return Dot(to,shot.direction);};
 assert(depth(nose)>shot.nearPlane&&depth(wheel)<shot.nearPlane&&depth(wall)>shot.farPlane&&shot.nearPlane>1);
 //heading stands in when the shoulders give no width, and gives the same shot for the same facing
 Shot byYaw;
 assert(Frame(head,head,head,true,0,byYaw)&&std::fabs(byYaw.eye.x-shot.eye.x)<.01f&&std::fabs(byYaw.eye.y-shot.eye.y)<.01f);
 assert(Frame(head,left,right,false,0,byYaw)&&std::fabs(byYaw.eye.y-shot.eye.y)<.01f);
 Shot east;assert(Frame(head,left,right,false,1.5707963f,east)&&east.eye.x>head.x+distance-.01f&&std::fabs(east.eye.y-head.y)<.01f);
 float nan=std::numeric_limits<float>::quiet_NaN();
 assert(!Frame({nan,0,0},left,right,true,0,shot)&&!Frame(head,head,head,true,nan,shot));

 //what was photographed is told from the cleared frame: an empty middle or one flat colour is no portrait
 const unsigned size=64,clear=0xFF0B0F0B;
 std::vector<unsigned> pixels(size*size,clear&0xFFFFFF);
 assert(!Drawn(pixels.data(),size,size,size*4,clear));
 std::fill(pixels.begin(),pixels.end(),0x00404040u);
 assert(!Drawn(pixels.data(),size,size,size*4,clear));
 std::fill(pixels.begin(),pixels.end(),clear);
 for(unsigned y=24;y<40;++y)for(unsigned x=20;x<44;++x)pixels[y*size+x]=0x00806040+(x<<8)+y;
 assert(Drawn(pixels.data(),size,size,size*4,clear));
 //alpha in the target is not part of the test, and a scrap in a corner is not a face
 std::fill(pixels.begin(),pixels.end(),clear&0xFFFFFF);
 for(unsigned y=0;y<8;++y)for(unsigned x=0;x<8;++x)pixels[y*size+x]=0x00FFFFFF-x;
 assert(!Drawn(pixels.data(),size,size,size*4,clear)&&!Drawn(nullptr,size,size,size*4,clear));
 return 0;
}
'''
with tempfile.TemporaryDirectory(prefix='race-podium-') as tmp:
 cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test';cpp.write_text(source)
 subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I'+str(ROOT),str(cpp),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)

podium=flat('drivables/RacePodium.cpp')
#the engine facts proved in IDA: the texture manager's render target maker (thiscall, ten arguments), the frame opened
#and closed around a render to a texture, the cull and draw pair, a culler and an accumulator from their constructors
for fact in ['kCreateRenderedTexture=0xB6D170,kBeginOffscreenFrame=0xB6B8D0,kEndOffscreenFrame=0xB6B790;',
 'kAccumulateGeometry=0xB6BEE0,kRenderScene=0xB6C0D0;','kAccumulatorCtor=0xB660D0,kCullingProcessCtor=0x4A0EB0,kSetAccumulator=0x4A0FD0;',
 'kNiNew=0xAA13E0,kUpdate=0xA59C60;','kCurrentAccumulator=0x11F95EC,kSetCurrentAccumulator=0xB54AC0;','kTargetStackDepth=0x11FA020;']:
 assert fact in podium,fact
assert 'ThisCall<BSRenderedTexture*>(kCreateRenderedTexture,textures,0,kSize,kSize,D3DFMT_X8R8G8B8,0,0,0,0,0,0);if(!target)return0;' in podium
assert 'CdeclCall<void>(kBeginOffscreenFrame,kClrFlag_All,group);' in podium and 'CdeclCall<void>(kEndOffscreenFrame);' in podium
assert 'CdeclCall<void>(kAccumulateGeometry,s_camera,scene,s_cull);CdeclCall<void>(kRenderScene,s_camera,s_accumulator);surface=RacePodiumTexture::Bound(renderer->device);' in podium
#the camera, culler and accumulator are made once and never freed, the accumulator from zeroed memory with the engine's own arguments
tools=podium[podium.index('staticboolTools()'):podium.index('staticvoidAim(')]
assert 's_camera=NiCamera::Create())' in tools and 's_camera->m_uiRefCount=1;' in tools
assert 'memset(memory,0,sizeof(BSShaderAccumulator));' in tools and 'ThisCall<BSShaderAccumulator*>(kAccumulatorCtor,memory,99,1,759);s_accumulator->m_uiRefCount=2;' in tools
assert 's_cull=ThisCall<BSCullingProcess*>(kCullingProcessCtor,memory,0);s_cull->topCullMode=kCull_IgnoreMultiBounds;ThisCall<void>(kSetAccumulator,s_cull,s_accumulator);' in tools
assert 'NiReleaseObject(s_c' not in podium and 'NiReleaseObject(s_a' not in podium
#camera columns are direction, up, right, and a parentless camera's world transform comes from one update
aim=podium[podium.index('staticvoidAim('):podium.index('staticboolBone(')]
assert 'constVec*axes[3]={&shot.direction,&shot.up,&shot.right};' in aim and 'rotate.cr[0][column]=axes[column]->x;' in aim
assert 'frustum.viewPort.l=frustum.viewPort.b=-shot.halfTan;frustum.viewPort.r=frustum.viewPort.t=shot.halfTan;frustum.dNear=shot.nearPlane;frustum.dFar=shot.farPlane;frustum.ortho=false;' in aim
assert aim.endswith('NiUpdateDatadata;ThisCall<void>(kUpdate,s_camera,&data);}')
#the capture runs only with no frame open, no target group in use and an empty target stack, and nothing is drawn
#or read unless the frame opened on the capture's own target
shoot=podium[podium.index('staticunsignedShoot('):podium.index('staticconstchar*PlayerName()')]
assert 'if(renderer->frameState!=NiRenderer::kFrmState_OutsideFrame||renderer->renderTargetGroup||*(UInt32*)kTargetStackDepth){' in shoot
portrait=podium[podium.index('staticvoid*Portrait('):podium.index('staticTESObjectREFR*Subject(')]
assert 'if(renderer->frameState==NiRenderer::kFrmState_InsideOffscreenFrame&&renderer->renderTargetGroup&&renderer->currentRTGroup==group){' in portrait
assert portrait.index('CdeclCall<void>(kBeginOffscreenFrame') < portrait.index('kAccumulateGeometry') < portrait.index('CdeclCall<void>(kEndOffscreenFrame);') < portrait.index('RacePodiumTexture::Make(')
#what the capture borrows from the scene is put back: the flags it cleared on the body and no others, the first person
#arms, the scene's light switch, the clear colour and the accumulator the engine was on
assert 'kShownFlags=NiAVObject::kNiFlag_Hidden|NiAVObject::kNiFlag_Culled;' in podium
assert 'UInt32flags=root->m_flags;' in portrait and 'root->m_flags&=~kShownFlags;' in portrait
assert 'root->m_flags=(root->m_flags&~kShownFlags)|(flags&kShownFlags);NiReleaseObject(root);' in portrait
assert 'InterlockedIncrement((volatileLONG*)&root->m_uiRefCount);UInt32flags=root->m_flags;' in portrait
assert 'if((root->m_flags&NiAVObject::kNiFlag_Hidden)&&!player)returnnullptr;' in portrait
for borrowed,returned in [('if(armsShown)arms->Hide();','if(armsShown)arms->Show();'),('scene->noLightProcessing=true;','scene->noLightProcessing=lightsHeld;'),
 ('renderer->backgroundColor=kBackdrop;','renderer->backgroundColor=background;'),('NiRefObject*current=*(NiRefObject**)kCurrentAccumulator;','CdeclCall<void>(kSetCurrentAccumulator,current);if(current)NiReleaseObject(current);')]:
 assert shoot.index(borrowed)<shoot.index('Portrait(subject')<shoot.index(returned),borrowed
assert 's_accumulator->shadowScene=scene;' in shoot and shoot.count('NiReleaseObject(target);')==1
#the player's head, shrunk out of the eye's way in first person riding, is given back for the photograph and taken again
assert 'boolshrunk=podium[i].player&&RiderFirstPerson::Hidden();if(shrunk)RiderFirstPerson::Reset();s_slots[i].texture=Portrait(subject,podium[i].player,renderer,group,scene,outcome);if(shrunk)RiderFirstPerson::Apply(pc,true);' in shoot
#a driver is looked up by ref id at the moment of the photograph, nothing of an actor is kept between calls
assert 'TESObjectREFR*subject=podium[i].player?pc:Subject(podium[i].driver);' in shoot
assert 'TESForm*form=driver?LookupForm(driver):nullptr;' in podium and 'returnref&&!ref->IsDeleted()?ref:nullptr;' in podium
assert not re.search(r'static(TESObjectREFR|Actor|PlayerCharacter|NiNode|NiAVObject|TESForm)\*s_',podium)
assert 'structSlot{void*texture=nullptr;charname[kNameSize]={};};' in podium
#a new capture and every release drop the old faces first, and a texture is only handed out on the device that made it
assert 'unsignedplaces=s_field.Podium(podium);Release();if(!places)return;' in podium
assert 'voidRelease(){for(Slot&slot:s_slots){RacePodiumTexture::Free(slot.texture);slot={};}s_field.Clear();s_shown=false;s_device=nullptr;}' in podium
assert 'if(place>=kPlaces||s_device!=GetRenderDevice())returnnullptr;returns_slots[place].texture;' in podium
#the player stands under the character's own name
assert 'constchar*own=podium[i].player?PlayerName():nullptr;strncpy_s(s_slots[i].name,own?own:podium[i].name,_TRUNCATE);' in podium

texture=flat('drivables/RacePodiumTexture.cpp')
#only a square render target of the asked size is read, into a texture a device reset leaves alone, opaque
assert 'desc.Width==size&&desc.Height==size&&(desc.Usage&D3DUSAGE_RENDERTARGET)&&desc.MultiSampleType==D3DMULTISAMPLE_NONE' in texture
assert 'RacePodiumPolicy::Drawn((constunsigned*)from.pBits,size,size,(unsigned)from.Pitch,clear)&&SUCCEEDED(device->CreateTexture(size,size,1,TextureUsage(),D3DFMT_A8R8G8B8,TexturePool(),&texture,nullptr))' in texture
assert 'staticboolOnDeviceReset(boolbefore,void*){if(before&&RenderDeviceEx())for(Slot&slot:s_slots){RacePodiumTexture::Free(slot.texture);slot.texture=nullptr;}returntrue;}' in podium
assert 'if(renderer!=s_resetOwner){ThisCall<UInt32>(0x86BAE0,renderer,OnDeviceReset,(void*)nullptr);s_resetOwner=renderer;}' in podium
assert 'target[x]=source[x]|0xFF000000;' in texture and 'D3DPOOL_DEFAULT' not in texture
assert 'if(copy)copy->Release();if(target)target->Release();returntexture;' in texture

draw=flat('drivables/RacePodiumDraw.cpp')
#no texture, no face: the place draws as a placard and the name stays under it, an empty place says so
assert 'if(void*texture=RacePodium::Texture(place)){draw->AddImage((ImTextureID)(uintptr_t)texture,' in draw and '}elsePlacard(draw,canvas,spot,top,place,taken);' in draw
assert 'if(!RacePodium::Shown())return;' in draw and 'taken?name:"NOFINISHER"' in draw and 'kOrdinal[kPlaces]={"1ST","2ND","3RD"};' in draw
assert 'floatBoardDrop(){returnRacePodiumPolicy::BoardDrop(RacePodium::Shown());}' in draw

racing=flat('drivables/Racing.cpp')
#every racer is offered and the photographs are taken before Stop retires the drivers
complete=racing[racing.index('staticvoidComplete()'):racing.index('staticvoidFormatRaceTime(')]
assert 'RacePodium::Offer(r.driver,r.name,!i,r.progress.finished&&!r.progress.dnf,r.remote,r.progress.finishTime);' in complete
assert complete.index('RacePodium::Offer(')<complete.index('RacePodium::Capture();')<complete.index('Stop(message);')
assert racing.count('RacePodium::Capture();')==1
#the faces go when the results are closed, when the next race starts, on a world change and on a load or new game
assert 's_phase=Idle;s_hudTime=0;ConfigMenu::SetRaceResults(s_results,false);RacePodium::Release();' in racing
assert 's_finishRequest=RaceFinish::None;ConfigMenu::SetRaceResults(s_results,false);RacePodium::Release();s_speechPoll=s_speechAfter=0;' in racing
select=racing[racing.index('staticvoidSelectTrack()'):racing.index('voidUpdate(floatdt)')]
assert 'RaceActorPreload::Release();RacePodium::Release();' in select
assert 'RaceActorPreload::Release();RacePodium::Release();' in racing[racing.index('voidReset(){++s_loanEpoch;'):]

menu=flat('drivables/ConfigMenu.cpp')
#the board moves down to make room and the strip is drawn on the board's canvas, after the frame's fade is set
board=menu[menu.index('voidDrawRaceResults('):menu.index('voidDrawChoice(')]
assert 'c.y=(display.y-740*c.scale)*.5f+RacePodiumDraw::BoardDrop()*c.scale;' in board
assert board.index('NativeUI::BeginFrame(s_raceResultsFade')<board.index('RacePodiumDraw::Draw(draw,c);')<board.index('Panel(draw,c,0,0,1240,740);')
policy=(ROOT/'drivables/RacePodiumPolicy.h').read_text()
assert 'kBoardWidth = 1240, kBoardHeight = 740, kCanvasHeight = 1000;' in policy and 'display.y/1000.0f' in board

project=(ROOT/'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')
for name in ['RacePodium.cpp','RacePodiumDraw.cpp','RacePodiumTexture.cpp']:assert f'<ClCompile Include="drivables\\{name}"' in project,name
#the direct3d half is built without the engine prefix
assert re.search(r'<ClCompile Include="drivables\\RacePodiumTexture\.cpp">\s*<ForcedIncludeFiles></ForcedIncludeFiles>',project)
print('PASS race podium: board order, placard fallbacks, layout, head framing, capture contract and every release path')
