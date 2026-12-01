#!/usr/bin/env python3
"""Compile the production launch snapshot and conservatively check roof clearance."""

import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--sanitize', action='store_true')
    args = parser.parse_args()
    code = (ROOT / 'drivables/HoodDamageRuntime.cpp').read_text()
    start = code.index('NiVector3 velocity(0, 0, 0);', code.index('void TearHood('))
    launch = code[start:code.index('UInt32 id = veh->refID;', start)]
    prelude = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include "drivables/BonnetFlight.h"
#include "drivables/BonnetProfiles.h"
#include "dynamics/HavokBody.h"
using UInt8=unsigned char;
using namespace Drivables;
const BonnetProfiles::Profile* bonnet=nullptr;
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct NiMatrix33 {float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};};
struct NiAVObject {NiMatrix33 axes;NiMatrix33& WorldRotate(){return axes;}} carNode;
struct TESObjectREFR {unsigned refID=1;};
struct VehicleSessionState {bool driving=true;} session;
namespace Drivables::HoodDamageAccess {struct Ride {bool driving;float velocityX,velocityY;};Ride RideFor(unsigned){return {session.driving,0,0};}}
struct hkpRigidBody {struct Motion {NiVector3 linVelocity,angVelocity;} motion;} sourceBody;
void* GetVehicleNode(TESObjectREFR*){return &carNode;}
void* HkResolveBody(TESObjectREFR*,UInt8**,NiAVObject**){return &sourceBody;}
float s_hkImpScale=2;
void capture(TESObjectREFR* veh,NiVector3& outLinear,NiVector3& outAngular){
LAUNCH
    outLinear=velocity;outAngular=angular;
}
float dot(NiVector3 a,NiVector3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
int main(){
    TESObjectREFR car;
    for (const auto& profile : BonnetProfiles::kProfiles) {
    bonnet=&profile;
    for(float yaw:{0.f,1.5707963f,2.565634f})for(float speed:{0.f,280.f,1015.f,2800.f}){
        float c=cosf(yaw),s=sinf(yaw),units=HavokBody::kVelScale*s_hkImpScale;
        carNode.axes.cr[0][0]=c;carNode.axes.cr[0][1]=-s;
        carNode.axes.cr[1][0]=s;carNode.axes.cr[1][1]=c;
        sourceBody.motion.linVelocity={c*speed*units,s*speed*units,7};
        sourceBody.motion.angVelocity={.2f,.3f,.4f};
        NiVector3 v,w;capture(&car,v,w);
        auto expected=BonnetFlight::ForSpeed(speed);
        expected.up*=bonnet->liftScale;
        NiVector3 delta{v.x-sourceBody.motion.linVelocity.x,v.y-sourceBody.motion.linVelocity.y,v.z-7};
        assert(fabsf(dot(delta,{c,s,0})-expected.forward*units)<.0001f);
        assert(fabsf(dot(delta,{-s,c,0}))<.0001f);
        assert(fabsf(delta.z-expected.up*units)<.0001f);
        NiVector3 spin{w.x-.2f,w.y-.3f,w.z-.4f};
        assert(fabsf(dot(spin,{-s,c,0})-expected.tumble)<.0001f);
        assert(fabsf(dot(spin,{c,s,0})-BonnetFlight::kRoll)<.0001f);
    }
    }
    //radius encloses the entire 88x99x16 panel for every tumble angle;
    //an infinite slab is stricter than the actual sloped front/rear hull.
    //rows from tools/validate_fleet_bonnets.py's clearance line over the shipped onebody
    struct Clearance {unsigned profileLow;float radius,roof,rear,front,x,z;};
    const Clearance hulls[]={
        {HighwaymanBonnet::kProfileLow,67,122.143f,-252.527f,188.481f,121.96665f,77.21285f},
        {CorvegaBonnet::kProfileLow,88,106.835f,-238.153f,214.245f,164.11307f,73.40023f},
        {OldRustyBonnet::kProfileLow,86,133.049f,-220.466f,192.115f,115.34294f,76.58129f},
        {PatrolBonnet::kProfileLow,84,130.499f,-186.055f,186.055f,119.62979f,91.94964f},
        {TruckBonnet::kProfileLow,122,242.587f,-390.138f,300.733f,221.29507f,171.46914f},
        {DeathCarBonnet::kProfileLow,93,173.38232f,-215.61757f,224.25414f,119.40473f,117.06933f},
        {TruckArmyBonnet::kProfileLow,122,283.912f,-390.826f,300.733f,221.29507f,171.46914f},
        {TruckFireBonnet::kProfileLow,122,277.025f,-390.138f,300.733f,221.29507f,171.07747f},
        {0x000C8A,82,128.950f,-209.065f,207.682f,127.14052f,81.46932f},
        {0x000C8C,86,117.860f,-255.428f,211.140f,140.46757f,74.49043f},
        {0x000DD0,73,135.280f,-148.024f,115.537f,66.44061f,83.93041f}
    };
    static_assert(sizeof(hulls)/sizeof(hulls[0])==sizeof(BonnetProfiles::kProfiles)/sizeof(BonnetProfiles::kProfiles[0]));
    for (const auto& hull:hulls) {
    bonnet=BonnetProfiles::Find(hull.profileLow);
    assert(bonnet&&bonnet->profileLow==hull.profileLow);
    for(float speed:{0.f,419.f,420.f,600.f,840.f,1015.f,2100.f,4200.f})for(float gravity:{686.f,980.f,1100.f}){
        //the new long/wide panels also need the minimum rearward-launch case
        if ((speed==419.f||speed==420.f||speed==600.f)
            && bonnet->profileLow!=TruckBonnet::kProfileLow
            && bonnet->profileLow!=DeathCarBonnet::kProfileLow) continue;
        auto launch=BonnetFlight::ForSpeed(speed);
        launch.up*=bonnet->liftScale;
        bool cleared=false;
        for(int step=30;step<=200;step++){
            float t=step*.01f;
            //include the NIF's .08 damping as a conservative reduction of travel
            float travel=(1-expf(-.08f*t))/.08f;
            float x=hull.x+launch.forward*travel;
            float z=hull.z+launch.up*travel-.5f*gravity*t*t;
            if(x+hull.radius<hull.rear||x-hull.radius>hull.front){cleared=true;break;}
            assert(z-hull.radius>hull.roof);
        }
        assert(cleared);
    }
    }
    //the old normal-only 260 GU/s launch couldn't lift the whole panel over the roof
    assert(77.21285f+260.f*260.f/(2*686.f)-67<122.143f);
    puts("bonnet flight: inherited momentum/spin, heading, bounded airflow, conservative roof clearance PASS");
}
'''.replace('LAUNCH', launch)
    with tempfile.TemporaryDirectory(prefix='bonnet-flight-') as temp:
        source, binary = Path(temp) / 'flight.cpp', Path(temp) / 'flight'
        source.write_text(prelude)
        flags = ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'] if args.sanitize else ['-O2']
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(source), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()
