#!/usr/bin/env python3
"""Compile the real bonnet snapshot/wind blocks and SDK NiTransform definition."""

import argparse
import os
import sys
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--sanitize', action='store_true')
    args = parser.parse_args()
    code = Path(os.environ.get('DRIVABLES_CORE_SOURCE', ROOT / 'Drivables.cpp')).read_text()
    owned = 'HoodDamage::Update' in code
    hood_code = (ROOT / 'drivables/HoodDamageRuntime.cpp').read_text() if owned else code
    sdk = (ROOT / 'internal/Ni_types.h').read_text()
    transform = sdk[sdk.index('struct NiTransform\n'):sdk.index('// 20\nstruct NiQuatTransform')]
    start = hood_code.index('NiTransform pose =', hood_code.index('void TearHood('))
    snapshot = hood_code[start:hood_code.index('NiVector3 velocity', start)]
    key = 'state.flutterPhase += dt' if owned else 's_hoodFlutterPhase += dt'
    start = hood_code.rfind('if (HoodDamageEnabled(veh)) {', 0, hood_code.index(key))
    end = hood_code.index('{', start) + 1
    depth = 1
    while depth:
        depth += (hood_code[end] == '{') - (hood_code[end] == '}')
        end += 1
    wind = hood_code[start:end]
    if owned:
        wind = ('struct State {float& flutterPhase;float& tearTimer;} state{s_hoodFlutterPhase,s_hoodTearTimer};\n'
                'struct Frame {unsigned vehicleID;float speed,velocityX,velocityY;} frame{s_vehRefID,s_trueHorizMS,s_fvWX,s_fvWY};\n' + wind)
    prelude = r'''
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <map>
#include <xmmintrin.h>
#include "drivables/BonnetProfiles.h"
#define __fastcall
struct NiVector3 {
    float x=0,y=0,z=0;
    operator float*() { return &x; }
    __m128 PS() const { return _mm_set_ps(0,z,y,x); }
};
struct NiMatrix33 {
    float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};
    operator float*() const { return const_cast<float*>(&cr[0][0]); }
    void FromEulerPRYInv(__m128) {}
};
'''
    fixtures = r'''
using namespace Drivables;
static const BonnetProfiles::Profile* bonnet=nullptr;
struct NiAVObject { NiTransform m_transformWorld; };
struct TESObjectREFR {};
static bool enabled=true,rejectRelease=false;
static unsigned s_vehRefID=1,releases=0;
static std::map<unsigned,unsigned> s_hoodStateMap;
static float s_trueHorizMS=0,s_hoodFlutterPhase=0,s_hoodTearTimer=0,s_fvWX=0,s_fvWY=0;
static bool HoodDamageEnabled(TESObjectREFR*) { return enabled; }
static void Log(const char*,...) {}
static void ApplyHoodPose(TESObjectREFR*,unsigned,float) {}
static void TearHood(TESObjectREFR*,float,float) {
    ++releases;if(!rejectRelease)s_hoodStateMap[s_vehRefID]=2;
}
static bool Near(float a,float b) { return std::isfinite(a)&&std::fabs(a-b)<0.0001f; }
'''
    tests = r'''
int main()
{
    for (const auto& profile : BonnetProfiles::kProfiles) {
    bonnet=&profile;
    const float* offset=bonnet->centerOffset;
    for(float scale: {0.5f,1.0f,2.0f}) {
        NiAVObject hood;
        hood.m_transformWorld.scale=scale;
        hood.m_transformWorld.translate={100,200,300};
        hood.m_transformWorld.rotate.cr[0][0]=0;
        hood.m_transformWorld.rotate.cr[0][1]=-1;
        hood.m_transformWorld.rotate.cr[1][0]=1;
        hood.m_transformWorld.rotate.cr[1][1]=0;
        NiTransform result;
        Capture(&hood,result);
        hood.m_transformWorld.scale=0.001f;
        if(!Near(result.scale,scale)||!Near(result.translate.x,100-offset[1]*scale)
            ||!Near(result.translate.y,200+offset[0]*scale)
            ||!Near(result.translate.z,300+offset[2]*scale)) return 1;
    }
    NiAVObject pitched;
    pitched.m_transformWorld.scale=1;
    pitched.m_transformWorld.rotate.cr[0][0]=0.8660254f;
    pitched.m_transformWorld.rotate.cr[0][2]=-0.5f;
    pitched.m_transformWorld.rotate.cr[2][0]=0.5f;
    pitched.m_transformWorld.rotate.cr[2][2]=0.8660254f;
    NiTransform raised;
    Capture(&pitched,raised);
    if(!Near(raised.scale,1)||!Near(raised.translate.x,0.8660254f*offset[0]-0.5f*offset[2])
        ||!Near(raised.translate.z,0.5f*offset[0]+0.8660254f*offset[2])) return 2;
    }
    TESObjectREFR vehicle;
    s_trueHorizMS=30;
    for(int i=0;i<100;++i) Wind(&vehicle,0.25f);
    if(releases) return 3;
    s_hoodStateMap[1]=1;
    s_trueHorizMS=12;
    for(int i=0;i<100;++i) Wind(&vehicle,0.25f);
    if(releases||s_hoodTearTimer!=0) return 4;
    s_trueHorizMS=13;
    for(int i=0;i<14;++i) Wind(&vehicle,0.25f);
    if(releases||s_hoodTearTimer!=3.5f) return 5;
    Wind(&vehicle,0.25f);
    for(int i=0;i<100;++i) Wind(&vehicle,0.25f);
    if(releases!=1||s_hoodStateMap[1]!=2) return 6;
    s_hoodStateMap[1]=1;s_hoodTearTimer=0.1f;s_trueHorizMS=0;
    Wind(&vehicle,1);
    if(s_hoodTearTimer!=0) return 7;
    enabled=false;s_trueHorizMS=30;
    for(int i=0;i<100;++i) Wind(&vehicle,0.25f);
    if(releases!=1||s_hoodTearTimer!=0) return 8;
    enabled=true;rejectRelease=true;
    for(int i=0;i<15;++i) Wind(&vehicle,0.25f);
    if(releases!=2||s_hoodTearTimer!=0) return 9;
    for(int i=0;i<14;++i) Wind(&vehicle,0.25f);
    if(releases!=2) return 10;
    Wind(&vehicle,0.25f);
    if(releases!=3||s_hoodTearTimer!=0) return 11;
    std::puts("SDK bonnet snapshot and production wind trigger PASS");
}
'''

    def source(body):
        return (prelude + transform + fixtures
                + 'static void Capture(NiAVObject* hood,NiTransform& result) {\n' + body
                + 'result.rotate=pose.rotate;result.translate=pose.translate;result.scale=pose.scale;\n}\n'
                + 'static void Wind(TESObjectREFR* veh,float dt) {\n' + wind + '\n}\n' + tests)

    with tempfile.TemporaryDirectory(prefix='bonnet-release-test-') as directory:
        output = str(Path(directory) / 'release-test')
        #zero automatic storage makes the SDK's uncopied field fail deterministically
        command = ['g++', '-std=c++17', '-O2', '-Wall', '-Wextra',
                   '-ftrivial-auto-var-init=zero', '-I', str(ROOT), '-x', 'c++', '-', '-o', output]
        if args.sanitize:
            command += ['-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']
        subprocess.run(command, input=source(snapshot), text=True, check=True)
        subprocess.run([output], check=True)
        old = snapshot.replace('pose.scale = hood->m_transformWorld.scale;', '')
        assert old != snapshot, 'missing explicit scale snapshot'
        subprocess.run(command, input=source(old), text=True, check=True)
        copied = subprocess.run([output], capture_output=True, text=True)
        assert copied.returncode == 0, f'sdk copy constructor must carry scale without the explicit snapshot: {copied}'
        print('sdk copy constructor carries scale for the pre-fix snapshot too')


if __name__ == '__main__':
    main()
