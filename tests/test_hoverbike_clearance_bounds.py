#!/usr/bin/env python3
"""Check occupied native-sphere containment and route identity invalidation offline."""

import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = r'''
#include "dynamics/HoverBikeClearanceBounds.h"
#include <cassert>
#include <limits>
#include <cstdio>
using namespace HoverBikeClearanceBounds;

Vec3 solve(const Pose& pose, Vec3 world) {
    double a[3][4] = {};
    const double rhs[3] = {double(world.x)-pose.position.x,
        double(world.y)-pose.position.y, double(world.z)-pose.position.z};
    for(unsigned r=0;r<3;r++) {
        for(unsigned c=0;c<3;c++) a[r][c]=pose.basis[c*3+r]*pose.scale;
        a[r][3]=rhs[r];
    }
    for(unsigned c=0;c<3;c++) {
        unsigned pivot=c;
        for(unsigned r=c+1;r<3;r++) if(std::fabs(a[r][c])>std::fabs(a[pivot][c])) pivot=r;
        for(unsigned j=0;j<4;j++) std::swap(a[c][j],a[pivot][j]);
        double divisor=a[c][c];
        for(unsigned j=0;j<4;j++) a[c][j]/=divisor;
        for(unsigned r=0;r<3;r++) if(r!=c) {
            double factor=a[r][c];
            for(unsigned j=0;j<4;j++) a[r][j]-=factor*a[c][j];
        }
    }
    return {float(a[0][3]),float(a[1][3]),float(a[2][3])};
}

bool inside(const Bounds& b, Vec3 p) {
    return p.x>=b.min.x && p.y>=b.min.y && p.z>=b.min.z
        && p.x<=b.max.x && p.y<=b.max.y && p.z<=b.max.z;
}

int main() {
    unsigned contained=0;
    for(float yaw:{0.f,.01f,.4f,1.5707963f,2.4f,3.14159265f})
    for(float pitch:{-.35f,0.f,.28f}) for(float roll:{-.2f,0.f,.2f})
    for(float scale:{.5f,1.f,1.7f,3.f}) for(float drift:{1.f,1.001f}) {
        float c=cosf(yaw),s=sinf(yaw),cp=cosf(pitch),sp=sinf(pitch),cr=cosf(roll),sr=sinf(roll);
        Pose pose; pose.position={20000,-37000,5500};pose.scale=scale;
        float matrix[9]={c*cp,s*cp,-sp, c*sp*sr-s*cr,s*sp*sr+c*cr,cp*sr,
            c*sp*cr+s*sr,s*sp*cr-c*sr,cp*cr};
        for(unsigned i=0;i<9;i++) pose.basis[i]=matrix[i]*drift;
        Sphere sphere{{20012,-37010,5600},65*scale};
        Bounds bounds; assert(ToLocal(sphere,pose,bounds));
        for(unsigned latitude=0;latitude<=16;latitude++) for(unsigned longitude=0;longitude<32;longitude++) {
            float z=2.f*latitude/16-1,angle=6.283185307f*longitude/32;
            float r=sqrtf(std::max(0.f,1-z*z))*sphere.radius;
            Vec3 point{sphere.center.x+r*cosf(angle),sphere.center.y+r*sinf(angle),sphere.center.z+z*sphere.radius};
            assert(inside(bounds,solve(pose,point)));contained++;
        }
    }
    Pose pose;
    Occupant riders[2]={{0x14,1,{{0,0,120},45},true},{0x1234,1,{{-55,0,130},50},true}};
    State state;
    auto solo=Update(state,1,pose,riders,1,8);
    assert(solo.valid && solo.count==1 && solo.version);
    auto same=Update(state,1,pose,riders,1,8);
    assert(same.version==solo.version);
    riders[0].sphere.center.x+=.1f;
    assert(Update(state,1,pose,riders,1,8).version==solo.version);
    riders[0].sphere.center.x+=20;
    auto extended=Update(state,1,pose,riders,1,8);
    assert(extended.version!=solo.version && extended.bounds.max.x>solo.bounds.max.x);
    riders[0].sphere.center.x=0;
    auto shrunk=Update(state,1,pose,riders,1,8);
    assert(shrunk.version==extended.version && Same(shrunk.bounds,extended.bounds));
    auto passenger=Update(state,1,pose,riders,2,8);
    assert(passenger.valid && passenger.version!=shrunk.version);
    assert(passenger.bounds.min.x<=-113 && passenger.bounds.max.z>=188);
    riders[1].poseReady=false;
    auto missing=Update(state,1,pose,riders,2,8);
    assert(!missing.valid && missing.version!=passenger.version);
    riders[1].poseReady=true;
    auto back=Update(state,1,pose,riders,2,8);
    assert(back.valid && back.version!=missing.version);
    riders[1].refID++;
    auto replacement=Update(state,1,pose,riders,2,8);
    assert(replacement.valid && replacement.version!=back.version);
    riders[1].visualGeneration++;
    auto mesh=Update(state,1,pose,riders,2,8);
    assert(mesh.version!=replacement.version);
    auto session=Update(state,2,pose,riders,2,8);
    assert(session.version!=mesh.version);
    pose.scale=2;
    auto rescaled=Update(state,2,pose,riders,2,8);
    assert(rescaled.version!=session.version && rescaled.bounds.max.z<session.bounds.max.z);
    auto margin=Update(state,2,pose,riders,2,12);
    assert(margin.version!=rescaled.version && margin.bounds.max.z>rescaled.bounds.max.z);
    assert(!Update(state,2,pose,riders,3,12).valid);
    assert(!Update(state,2,pose,nullptr,1,12).valid);
    assert(!Update(state,2,pose,riders,0,12).valid);
    assert(!Update(state,0,pose,riders,2,12).valid);
    assert(!Update(state,2,pose,riders,2,-1).valid);
    assert(!Update(state,2,pose,riders,2,std::numeric_limits<float>::infinity()).valid);
    assert(!Update(state,2,pose,riders,2,std::numeric_limits<float>::quiet_NaN()).valid);
    pose.scale=0;assert(!Update(state,2,pose,riders,2,8).valid);
    pose.scale=-1;assert(!Update(state,2,pose,riders,2,8).valid);
    pose.scale=1;pose.basis[0]=-1;assert(!Update(state,2,pose,riders,2,8).valid);
    pose.basis[0]=1;pose.basis[3]=.2f;assert(!Update(state,2,pose,riders,2,8).valid);
    pose.basis[3]=0;pose.basis[0]=std::numeric_limits<float>::quiet_NaN();
    assert(!Update(state,2,pose,riders,2,8).valid);
    pose=Pose();riders[1].sphere.radius=0;assert(!Update(state,2,pose,riders,2,8).valid);
    riders[1].sphere.radius=std::numeric_limits<float>::infinity();assert(!Update(state,2,pose,riders,2,8).valid);
    riders[1].sphere.radius=50;riders[1].sphere.center.z=10000;
    assert(!Update(state,2,pose,riders,2,8).valid);
    riders[1].sphere.center.z=130;riders[1].visualGeneration=0;
    assert(!Update(state,2,pose,riders,2,8).valid);
    riders[1].visualGeneration=1;riders[1].refID=0;
    assert(!Update(state,2,pose,riders,2,8).valid);
    riders[1].refID=0x1234;
    auto restored=Update(state,2,pose,riders,2,8);assert(restored.valid);
    state.result.version=std::numeric_limits<std::uint32_t>::max();
    assert(Update(state,3,pose,riders,2,8).version==1);
    //native spheres must not be clipped against the hull floor just to fit a gap
    riders[0].sphere={{0,0,60},80};
    auto floor=Update(state,4,pose,riders,1,8);
    assert(floor.valid && floor.bounds.min.z<=-28);
    std::printf("%u sphere points contained; occupancy, scale, identity and unknown-data gates passed\n",contained);
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="hover-clearance-") as directory:
        path = Path(directory)
        source, exe = path / "bounds.cpp", path / "bounds"
        source.write_text(SOURCE)
        command = ["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT), str(source), "-o", str(exe)]
        if args.sanitize:
            command += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
        subprocess.run(command, check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
