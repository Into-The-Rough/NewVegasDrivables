"""A course's raiders have their textures made at the race start and kept, so meeting one mid-race loads nothing."""
from pathlib import Path
import re
ROOT=Path(__file__).resolve().parents[1]
flat=lambda path:re.sub(r'\s+','',(ROOT/path).read_text())
pre=flat('drivables/RaceActorPreload.cpp')
#the engine's own names for what a character draws with: TESRace::GetBodyTextureFileName, the skin normal map as
#BipedAnim::QueueSkinTexture builds it, the head parts as BSFaceGenManager::QueueHeadParts builds them
assert 'for(intpart=2;part<=4;part++){if(!ThisCall<bool>(0x614640,race,npc,part,path))continue;Texture(path);' in pre
assert 'CdeclCall<void>(0xB4F5E0,twin,path,"_n",true);Texture(twin);' in pre
assert 'snprintf(path,sizeofpath,"Textures\\\\%s",texture);Texture(path);CdeclCall<void>(0x48E660,path,twin);Texture(twin);' in pre
#textures come through the engine's cache, so the actor finds the same ones
assert 'CdeclCall<void>(0xB55840,path,true,&texture,true,false);Keep(texture);' in pre
assert 'if(!set||*(UInt32*)set!=kVtbl_BSShaderTextureSet)return;for(unsignedslot=0;slot<6;slot++){NiTexture*texture=nullptr;set->GetTexture(slot,&texture);Keep(texture);}' in pre
#every texture handed over is either kept once or given straight back, and has its device copy before the race
keep=pre[pre.index('staticvoidKeep(NiTexture*texture)'):pre.index('staticvoidTexture(constchar*path)')]
assert 'if(held){NiReleaseObject(texture);return;}' in keep and keep.count('s_textures[s_textureCount++]=texture;')==1
assert 'if(*(UInt32*)texture==kVtbl_NiSourceTexture&&!texture->textureData)((NiSourceTexture*)texture)->CreateRendererData();' in keep
#a model read for its texture sets is given back to the loader
assert 'Walk(loader->LoadModel(full,0,true,false,false),0);((void(__thiscall*)(void*,constchar*,UInt8,int))kUnloadFile)(loader,full,1,1);' in pre
assert 'voidRelease(){for(unsignedi=0;i<s_textureCount;i++)NiReleaseObject(s_textures[i]);s_textureCount=s_baseCount=0;}' in pre
#the same kinds held again cost nothing
assert 'if(count==s_baseCount&&(!count||!memcmp(bases,s_bases,count*sizeof*bases)))return;Release();' in pre
racing=flat('drivables/Racing.cpp')
assert 'if(enabled&&entry.category==1&&kindCount<8&&std::find(kinds,kinds+kindCount,entry.ref.base)==kinds+kindCount)kinds[kindCount++]=entry.ref.base;' in racing
assert 'RaceActorPreload::Hold(kinds,kindCount);s_coursePoll=0;' in racing
assert 's_graphicCount=s_courseCount=0;RaceActorPreload::Release();' in racing
#a save load, a new game and the main menu reset the module without a world change to follow
assert 'RaceAudio::Reset();RaceActorPreload::Release();' in racing[racing.index('voidReset(){++s_loanEpoch;'):]
assert 'drivables\\RaceActorPreload.cpp' in (ROOT/'DrivablesNVSE.vcxproj').read_text(encoding='utf-8-sig')
print('PASS race actor preload: skin, head and worn textures held from the race start through the engine cache')
