#!/usr/bin/env python3
"""Exercise production door-hit admission for cars with either door absent."""

import argparse
from pathlib import Path
import subprocess
import tempfile


def function(code,marker):
    start=code.index(marker);brace=code.index('{',start);depth=0
    for i in range(brace,len(code)):
        depth+=(code[i]=='{')-(code[i]=='}')
        if not depth:return code[start:i+1]
    raise AssertionError(marker)

ROOT=Path(__file__).resolve().parents[1]


def main():
    parser=argparse.ArgumentParser();parser.add_argument('--sanitize',action='store_true');args=parser.parse_args()
    code=(ROOT/'drivables/DoorDamageRuntime.cpp').read_text()
    hit=function(code,'bool DoorHitCheck(')
    source=r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include "drivables/DoorDamage.h"
using namespace Drivables;
using UInt32=unsigned;
struct NiVector3 {float x=0,y=0,z=0;};
struct NiAVObject {struct Transform {NiVector3 translate;} m_transformWorld;} node;
float yaw=0;
NiVector3 WorldDeltaToLocal(NiAVObject*,NiVector3 p){return {cosf(yaw)*p.x+sinf(yaw)*p.y,-sinf(yaw)*p.x+cosf(yaw)*p.y,p.z};}
NiVector3 world(float x,float y,float z){return {cosf(yaw)*x-sinf(yaw)*y+10000,sinf(yaw)*x+cosf(yaw)*y+20000,z+200};}
constexpr unsigned kFormType_TESObjectREFR=58;
struct TESForm {unsigned refID=0,typeID=0;};
struct TESObjectREFR:TESForm {TESObjectREFR(){refID=19;typeID=kFormType_TESObjectREFR;}} vehicle;
TESForm* LookupForm(unsigned id){return id==vehicle.refID?&vehicle:nullptr;}
template<size_t N>void strcpy_s(char(&out)[N],const char* in){std::snprintf(out,N,"%s",in);}
struct PlayerCharacter:TESObjectREFR {static PlayerCharacter* GetSingleton(){static PlayerCharacter pc;return &pc;}};
struct Projectile {TESObjectREFR* sourceRef=nullptr;float hitDamage=20;} projectile;
struct Config {bool doorDamage=true,animatedDoors=true,qualifiedForms=false;unsigned doorLeftLow=1,doorRightLow=0;float doorHealth=45;char sndDoorTear[96]="tear";} cfg,s_cfgGlobal;
namespace VehicleAddonParts {unsigned DoorProp(unsigned,int){assert(false);return 0;}}
struct Session {bool driving=false;unsigned vehRefID=19;} s_playerSession;
bool DoorDamageEnabled(){return s_cfgGlobal.doorDamage;}
bool DoorDamagePlayerDriving(unsigned id){return s_playerSession.driving&&s_playerSession.vehRefID==id;}
GeneratedDoorProfiles::Profile shape={99,{{{-10,40,30},{20,80,90},{}},{{-10,-80,30},{20,-40,90},{}}},DoorDamage::kLeft};
bool hasConfig=true,hasProfile=true,hasRoot=true;
std::map<unsigned,DoorDamage::State> s_doorDamageMap;
unsigned spawns=0,poses=0,sounds=0,notes=0;
unsigned DoorProfileID(TESObjectREFR*){return shape.formLow;}
Config* ProfileForForm(unsigned){return hasConfig?&cfg:nullptr;}
const GeneratedDoorProfiles::Profile* DoorProfile(TESObjectREFR*){return hasProfile?&shape:nullptr;}
void* GetVehicleNode(TESObjectREFR*){return hasRoot?&node:nullptr;}
void NoteSeenVehicle(unsigned){++notes;}
void Log(const char*,...){}
bool SpawnDetachedDoor(TESObjectREFR*,const Config& c,const GeneratedDoorProfiles::Profile& p,unsigned side){
    assert(p.presentMask&DoorDamage::SideBit(side));assert(side?c.doorRightLow:c.doorLeftLow);++spawns;return true;
}
void ApplyDoorDamageState(TESObjectREFR*){++poses;}
void PlayVehicleSound(const char* path,float){assert(!std::strcmp(path,"tear"));++sounds;}
HIT
void reset(){
    cfg=Config();s_cfgGlobal=Config();s_playerSession=Session();projectile=Projectile();
    hasConfig=hasProfile=hasRoot=true;s_doorDamageMap.clear();spawns=poses=sounds=notes=0;
    node.m_transformWorld.translate={10000,20000,200};
}
int main(){
    for(float y:{0.f,.7f,1.57f})for(unsigned mask:{1u,2u,3u})for(unsigned side:{0u,1u}){
        reset();yaw=y;shape.presentMask=mask;cfg.doorLeftLow=mask&1;cfg.doorRightLow=mask&2;
        auto hit=world(0,side?-60:60,60);bool present=mask&DoorDamage::SideBit(side);
        for(unsigned i=0;i<4;i++)assert(DoorHitCheck(&vehicle,hit,&projectile)==present);
        assert(spawns==present&&poses==present&&sounds==present);
        assert(present? s_doorDamageMap[19].missingMask==DoorDamage::SideBit(side):s_doorDamageMap.empty());
        s_doorDamageMap.clear();projectile.hitDamage=45;
        assert(DoorHitCheck(&vehicle,hit,&projectile)==present);assert(spawns==(present?2u:0u));
    }
    reset();shape.presentMask=DoorDamage::kLeft;cfg.doorRightLow=99;
    assert(!DoorHitCheck(&vehicle,world(0,-60,60),&projectile)&&s_doorDamageMap.empty());
    for(unsigned i=0;i<9;i++){
        reset();shape.presentMask=DoorDamage::kBoth;
        if(i==0)cfg.doorLeftLow=0;if(i==1)hasConfig=false;if(i==2)hasProfile=false;
        if(i==3)hasRoot=false;if(i==4)s_cfgGlobal.doorDamage=false;if(i==5)cfg.animatedDoors=false;
        if(i==6)cfg.doorHealth=0;if(i==7)s_playerSession.driving=true,projectile.sourceRef=PlayerCharacter::GetSingleton();
        assert(!DoorHitCheck(i==8?nullptr:&vehicle,world(0,60,60),&projectile));
        assert(s_doorDamageMap.empty()&&!spawns);
    }
    reset();assert(!DoorHitCheck(&vehicle,world(0,60,60),nullptr));
    projectile.hitDamage=0;assert(DoorHitCheck(&vehicle,world(0,60,60),&projectile)&&!spawns&&!notes);
    puts("single doors: production hit gate, either side, missing props, absent sides, damage/repair, yaw and driver guards PASS");
}
'''.replace('HIT',hit)
    with tempfile.TemporaryDirectory(prefix='single-door-') as temp:
        path=Path(temp)/'test.cpp';binary=Path(temp)/'test';path.write_text(source)
        flags=['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'] if args.sanitize else ['-O2']
        subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(path),'-o',str(binary)],check=True)
        subprocess.run([str(binary)],check=True)


if __name__=='__main__':main()
