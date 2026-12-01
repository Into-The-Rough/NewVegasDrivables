from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "drivables/HavokPhysics.cpp").read_text()
start = source.index("\t\tHkBodyTouch riderTouch;")
end = source.index("\t\tHavokBody::PhysicalRolloverEvent event", start)
prefix = '#include "dynamics/MotorcycleRiderRelease.h"\n#include <cassert>\n#include <initializer_list>\nstruct HkBodyTouch {};\nbool touch=false, engaged=true, s_aiDriving=false, s_mountPhase=false, s_impactBailoutPending=false;\nstruct {bool passiveMotion=false;float motorcycleSideFallTime=0;} session;\nauto s_cur=&session;\nstruct {bool motorcycle=true,bicycle=true,hoverBike=false;} s_cfg;\nstruct {float upDot=.39f;} s_hkFrame;\nstruct {float tippedTime=0;} s_hkRollover;\nnamespace SupportRide { bool Engaged(){return engaged;} float Up(float u){return u;} }\nbool HkRecentBodyTouch(float, HkBodyTouch&){return touch;}\nvoid Log(const char*,...){}\nstruct {struct {struct {struct {float cr[3][4]={{1,0,0,0},{0,1,0,0},{0,0,1,0}};} rotation;} transform;} motionState;} motionFixture;\nstruct {decltype(motionFixture) motion;} rigid;auto body=&rigid;\nvoid step(bool clearAir=false,float linearSpeed=20) {float dt=1.f/60;bool nearGround=true;\n'
suffix = '\n}\nint main(){\nstep();assert(s_impactBailoutPending);\ns_impactBailoutPending=false;s_aiDriving=true;step();assert(!s_impactBailoutPending);s_aiDriving=false;\nsession.passiveMotion=true;step();assert(!s_impactBailoutPending);session.passiveMotion=false;\ns_mountPhase=true;step();assert(!s_impactBailoutPending);s_mountPhase=false;\ns_cfg.motorcycle=false;step();assert(!s_impactBailoutPending);s_cfg.motorcycle=true;\ns_cfg.hoverBike=true;step();assert(!s_impactBailoutPending);s_cfg.hoverBike=false;\nstep(true);assert(!s_impactBailoutPending);\nengaged=false;step();assert(!s_impactBailoutPending);\ntouch=true;step();assert(s_impactBailoutPending);\ns_impactBailoutPending=false;s_hkFrame.upDot=.94f;touch=false;engaged=true;\nauto& r=body->motion.motionState.transform.rotation.cr;r[2][2]=.438f;r[1][2]=.895f;\nfor(int i=0;i<20;i++)step(false,.1f);assert(!s_impactBailoutPending);\ns_mountPhase=true;step(false,.1f);assert(session.motorcycleSideFallTime==0);s_mountPhase=false;\nfor(int i=0;i<20;i++)step(false,.1f);assert(!s_impactBailoutPending);\nfor(int i=0;i<11;i++)step(false,.1f);assert(s_impactBailoutPending);\nstep(false,.1f);assert(session.motorcycleSideFallTime==0);\nengaged=false;touch=false;r[1][2]=0;\nfor(bool inAir:{false,true}) {\n s_impactBailoutPending=false;\n for(int i=0;i<=30;i++) {\n  float angle=i*12*.0174532925f;\n  s_hkFrame.upDot=r[2][2]=std::cos(angle);r[0][2]=-std::sin(angle);\n  step(inAir);\n }\n assert(s_impactBailoutPending==!inAir);\n}\ns_hkFrame.upDot=r[2][2]=1;engaged=true;step();assert(!s_impactBailoutPending);\ns_hkFrame.upDot=r[2][2]=-.9f;engaged=false;step();assert(s_impactBailoutPending);\n}\n'
with tempfile.TemporaryDirectory() as folder:
    cpp = Path(folder) / "adapter.cpp"
    exe = Path(folder) / "adapter"
    cpp.write_text(prefix + source[start:end] + suffix)
    subprocess.run(["g++", "-std=c++17", "-fsanitize=address,undefined", "-no-pie", "-I", str(ROOT), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
    for mode, flags in [('release', ['-O2']), ('sanitized', ['-O1', '-fsanitize=address,undefined', '-no-pie'])]:
        binary = Path(folder) / mode
        subprocess.run(['g++', '-std=c++17', *flags, str(ROOT / 'tests/MotorcycleRiderReleaseHarness.cpp'), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
print("PASS production rider-release adapter: player/AI, passive, mounting, motorcycle/car/hover, air, tyre/hull contact")
