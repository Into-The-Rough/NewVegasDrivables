#!/usr/bin/env python3
"""Contain arbitrary horizontal-axis swings and intermediate yaw orientations."""

import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = r'''
#include "dynamics/HoverBikeSweepBounds.h"
#include <cassert>
#include <cstdio>
using namespace HoverBikeSweepBounds;

Vec3 rotate(Vec3 p,double yaw,double axis,double tilt) {
    //independent rodrigues evaluation; the swing axis lies in the xy plane
    double nx=cos(axis),ny=sin(axis),c=cos(tilt),s=sin(tilt),dot=nx*p.x+ny*p.y;
    double x=p.x*c+ny*p.z*s+nx*dot*(1-c);
    double y=p.y*c-nx*p.z*s+ny*dot*(1-c);
    double z=p.z*c+(nx*p.y-ny*p.x)*s;
    return {float(cos(yaw)*x-sin(yaw)*y),float(sin(yaw)*x+cos(yaw)*y),float(z)};
}

bool inside(const Bounds& b,Vec3 p) {
    return p.x>=b.min.x && p.y>=b.min.y && p.z>=b.min.z
        && p.x<=b.max.x && p.y<=b.max.y && p.z<=b.max.z;
}

int main() {
    unsigned contained=0;
    const Vec3 minima[]={{-100.8f,-49.1f,23.3f},{-30,-140,-75},{0,0,0},{-3,-4,-5}};
    const Vec3 maxima[]={{100.7f,49.2f,133.8f},{60,10,230},{0,0,100},{3,4,5}};
    for(unsigned shape=0;shape<4;shape++) for(float yaw:{-3.12f,-1.5707963f,-.01f,.5f,3.12f,6.2f})
    for(float half:{0.f,.003f,.1f,.5f,float(kPi)}) for(float tilt:{0.f,.18f,.6f,float(kPi/2)}) {
        Vec3 mn=minima[shape],mx=maxima[shape];
        auto b=Build(mn,mx,yaw,half,tilt);assert(b.valid);
        for(unsigned yc=0;yc<=10;yc++) for(unsigned ac=0;ac<16;ac++)
        for(unsigned tc=0;tc<=5;tc++) for(unsigned corner=0;corner<8;corner++) {
            Vec3 p{corner&1?mx.x:mn.x,corner&2?mx.y:mn.y,corner&4?mx.z:mn.z};
            double actualYaw=yaw+std::min(double(half),kPi)*(2.*yc/10-1);
            double actualTilt=std::min(double(tilt),kPi/2)*tc/5;
            assert(inside(b,rotate(p,actualYaw,2*kPi*ac/16,actualTilt)));contained++;
        }
    }
    //a critical orientation inside the interval exceeds both endpoint widths
    auto critical=Build({100,10,0},{100,10,0},0,.5f,0);
    assert(critical.valid && critical.max.x>=std::hypot(100.f,10.f));
    //vertical maximum can occur inside the allowed tilt interval too
    auto vertical=Build({1,0,100},{1,0,100},0,0,.18f);
    assert(vertical.max.z>=std::hypot(1.f,100.f));
    auto negative=Build({1,0,-100},{1,0,-100},0,0,.18f);
    assert(negative.min.z<=-std::hypot(1.f,100.f));
    auto narrow=Build(minima[0],maxima[0],0,.04f,.18f);
    auto spin=Build(minima[0],maxima[0],0,float(kPi),.18f);
    assert(narrow.valid && spin.valid && narrow.max.y-narrow.min.y<170);
    assert(spin.max.y-spin.min.y>260);
    assert(narrow.min.z<=-std::hypot(100.8f,49.2f)*sin(.18)+23.3*cos(.18));
    for(double yaw:{-3.13,-1.1,0.,.9,3.13}) for(unsigned axis=0;axis<31;axis++)
    for(double tilt:{0.,.01,.18,.6}) {
        Vec3 x=rotate({1,0,0},yaw,2*kPi*axis/31,tilt);
        Vec3 y=rotate({0,1,0},yaw,2*kPi*axis/31,tilt);
        Vec3 z=rotate({0,0,1},yaw,2*kPi*axis/31,tilt);
        double twist=atan2(double(x.y)-y.x,double(x.x)+y.y);
        assert(fabs(std::remainder(twist-yaw,2*kPi))<.000001);
        assert(fabs(acos(double(z.z))-tilt)<.0001);
    }
    float hugeYaw=std::numeric_limits<float>::max();
    auto huge=Build(minima[0],maxima[0],hugeYaw,.04f,.18f);
    assert(huge.valid && inside(huge,rotate(maxima[0],double(hugeYaw),.3,.18)));
    float nan=std::numeric_limits<float>::quiet_NaN(),inf=std::numeric_limits<float>::infinity();
    assert(!Build({nan,0,0},{1,1,1},0,0,0).valid);
    assert(!Build({0,0,0},{inf,1,1},0,0,0).valid);
    assert(!Build({1,0,0},{0,1,1},0,0,0).valid);
    assert(!Build({0,0,0},{1,1,1},nan,0,0).valid);
    assert(!Build({0,0,0},{1,1,1},0,inf,0).valid);
    assert(!Build({0,0,0},{1,1,1},0,-.01f,0).valid);
    assert(!Build({0,0,0},{1,1,1},0,float(kPi)+.01f,0).valid);
    assert(!Build({0,0,0},{1,1,1},0,0,nan).valid);
    assert(!Build({0,0,0},{1,1,1},0,0,-.01f).valid);
    assert(!Build({0,0,0},{1,1,1},0,0,float(kPi/2)+.01f).valid);
    float largest=std::numeric_limits<float>::max();
    assert(!Build({-largest,-largest,-largest},{largest,largest,largest},0,1,1).valid);
    std::printf("%u swept corners contained; width %.2f versus full-yaw %.2f GU\n",contained,
        narrow.max.y-narrow.min.y,spin.max.y-spin.min.y);
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="hover-sweep-") as directory:
        path = Path(directory)
        source, exe = path / "sweep.cpp", path / "sweep"
        source.write_text(SOURCE)
        command = ["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT), str(source), "-o", str(exe)]
        if args.sanitize:
            command += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
        subprocess.run(command, check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
