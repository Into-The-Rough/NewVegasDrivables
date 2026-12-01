#!/usr/bin/env python3
"""Replay shipped convex faces through production bumper contact admission."""

import re
from itertools import combinations
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from build_vehicle_bumpers import SPECS,model_path,load,N


def main():
    #imported cars and the motorcycle trim are authored outside the bumper builder
    imported={'interceptor':dict(profile=0x000C8A,parts=[0,1]),'desoto':dict(profile=0x000C8C,parts=[0,1]),
              'jeep_army':dict(profile=0x000DD0,parts=[0,1]),
              'motorcycle':dict(profile=0x000AE9,parts=[0,1])}
    samples=[]
    for car,spec in {**SPECS,**imported}.items():
        model=load(model_path(car));body=model.roots[0].collision_object.body
        assert all(getattr(body.translation,a)==0 for a in 'xyz')
        assert (body.rotation.x,body.rotation.y,body.rotation.z,body.rotation.w)==(0,0,0,1)
        assert model.roots[0].scale==1
        for shape in body.shape.get_global_iterator():
            if not isinstance(shape,N.bhkConvexVerticesShape):continue
            for normal in shape.normals:
                n=[getattr(normal,a) for a in 'xyz']
                if abs(n[0])<.55:continue
                side=int(n[0]<0)
                if side>=len(spec['parts']):continue
                face=[v for v in shape.vertices if abs(sum(getattr(v,a)*n[i] for i,a in enumerate('xyz'))+normal.w)<.03]
                if len(face)<3:continue
                points=[[getattr(v,a)*7 for a in 'xyz'] for v in face]
                center=[sum(p[i] for p in points)/len(points) for i in range(3)]
                points += [[a[i]*(1-t)+b[i]*t for i in range(3)]
                           for a,b in combinations(points,2) for t in (.25,.5,.75)]
                points += [[(p[i]+center[i])*0.5 for i in range(3)] for p in points]+[center]
                for p in points:
                    vec=lambda x:'{'+','.join(f'{v:.9f}f' for v in x)+'}'
                    samples.append('{'+f'{spec["profile"]},{side},'+vec(p)+','+vec(n)+'}')
    assert len(samples)>100
    code=r'''
#define main PolicyMain
#include "tests/BumperContactsHarness.cpp"
#undef main
struct Sample {unsigned profile,side;float point[3],normal[3];};
static const Sample samples[]={SAMPLES};
int main(){
    PolicyMain();unsigned hits=0,assemblies=0;
    for(const auto& profile:BumperProfiles::kProfiles)for(unsigned side=0;side<profile.count;++side){
        ++assemblies;
        Bumpers::Reset();Fixture f(100,profile.profileLow);unsigned admitted=0;
        f.front.name=profile.parts[0].node;if(profile.count>1)f.rear.name=profile.parts[1].node;
        for(const auto& s:samples){
            if(s.profile!=profile.profileLow||s.side!=side)continue;
            auto shot=Bumpers::CaptureCrash(&f.ref,s.point,s.normal,10);
            if(shot.refID){assert(shot.side==side);++admitted;}
        }
        //the motorcycle's rack sits inside the rear tyre's reach: a crash meets the tyre, the rack only takes shots and blows
        bool interior=profile.profileLow==0x000AE9&&side==1;
        if(!admitted&&!interior)fprintf(stderr,"no native convex contacts admitted profile %X side %u\n",profile.profileLow,side);
        assert(interior?!admitted:admitted>0);hits+=admitted;
    }
    printf("shipped convex contact PASS: %u actual hull-face samples across all %u bumper assemblies; identity collider-to-model basis\n",hits,assemblies);
}
'''.replace('SAMPLES',','.join(samples))
    #the linked matrix primitive must remain the sdk implementation, not an invented inverse
    full=(ROOT/'internal/havok.cpp').read_text()
    start=full.index('__declspec(naked) __m128 __vectorcall hkMatrix3x4::MultiplyVector(')
    end=full.index('__declspec(naked)',start+1)
    linked=(ROOT/'internal/havok_math.cpp').read_text()
    linked=linked[linked.index('__declspec(naked)'):]
    linked=linked.replace('kHavokXyzMask','PS_XYZ0Mask')
    assert re.sub(r'\s+','',full[start:end])==re.sub(r'\s+','',linked)
    with tempfile.TemporaryDirectory(prefix='bumper-contact-mesh-') as tmp:
        source=Path(tmp)/'mesh.cpp';source.write_text(code)
        for flags in (['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']):
            exe=Path(tmp)/'mesh'
            subprocess.run(['g++','-std=c++17','-pthread','-Wno-multichar',*flags,'-I',str(ROOT),str(source),str(ROOT/'drivables/VehicleAddonParts.cpp'),str(ROOT/'tests/VehicleAddonPartsLegacyFixtures.cpp'),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)


if __name__=='__main__':main()
