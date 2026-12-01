#!/usr/bin/env python3
"""Keep the parked/punctured tyre assertions against actual moved mount kernels.

These older fixtures use flat fake banks; only signatures and storage spelling are
adapted. MountSuspensionHarness separately compiles the unmodified complete owner.
"""
from pathlib import Path
import re
import subprocess
import sys
import tempfile
ROOT=Path(__file__).resolve().parents[1]
import SuspensionFixtureSchema as integration
from SuspensionFixtureSchema import legacy_bank_schema
block=integration.block
baseline=subprocess.check_output(['git','show',integration.BASE+':Drivables.cpp'],cwd=ROOT,text=True)
core=legacy_bank_schema((ROOT/'Drivables.cpp').read_text())
owner=(ROOT/'drivables/MountSuspension.cpp').read_text()
parked=(ROOT/'drivables/RestingVehicle.cpp').read_text()
parked=parked[parked.index('namespace Drivables::RestingVehicle'):].replace('namespace Drivables::RestingVehicle','namespace RestingVehicle',1)
bindings='namespace RestingVehicle {\n'+'\n'.join(block(core,marker) for marker in ['unsigned TyreMask(', 'bool CurrentLift(', 'void InvalidateTyreVisual(', 'SceneQueries::Context QueryContext('])+'\n}'
bindings=bindings.replace('->wheelClearance.wheelClearanceLift','->wheelClearanceLift')
def body(text):return text[text.index('{')+1:-1]
def flat(text):
    for field in integration.MOUNT:
        replacement='s_cur->'+field if field.startswith('resting') else 's_'+field
        text=text.replace('state.'+field,replacement)
    text=re.sub(r'\b(?:springs|chassis|contacts)\.(\w+)',r's_\1',text)
    return text.replace('clearance.wheelClearanceLift','s_cur->wheelClearanceLift').replace('config.','s_cfg.').replace('config,','s_cfg,').replace('config)','s_cfg)').replace('RestingVehicle::','').replace('deflate[','s_tyreDeflate[')
puncture=(ROOT/'drivables/PuncturedTyre.cpp').read_text();puncture=puncture[puncture.index('namespace Drivables::PuncturedTyre'):]
for mode in ['frozen','owner']:
    capture=block(baseline,'bool CaptureMount(') if mode=='frozen' else 'bool CaptureMount(TESObjectREFR* veh){'+flat(body(block(owner,'static bool CaptureResting(')))+'}'
    seed=block(baseline,'void SeedMount(') if mode=='frozen' else 'void SeedMount(TESObjectREFR* veh,const float* ground,float pitch,float roll){'+flat(body(block(owner,'void Seed('))).replace('\n\t\tconst float* ground = frame.ground;\n\t\tfloat pitch = frame.contactPitch, roll = frame.contactRoll;','')+'}'
    capture=capture.replace('s_cur->wheelClearance.wheelClearanceLift','s_cur->wheelClearanceLift')
    restore=(re.sub(r'\bs_(nodeRest\w*)',r'state.\1',block(baseline,'static void RestoreNodeRest(')).replace('static void RestoreNodeRest(UInt8* root)','void Restore(State& state, UInt8* root)',1)
             if mode=='frozen' else block(owner,'void Restore(State& state, UInt8* root)'))
    restore=block(owner,'void Bind(State& state, UInt8* root)')+'\n'+restore
    with tempfile.TemporaryDirectory(prefix='mount-adapters-') as temporary:
        work=Path(temporary)
        (work/'RestingVehicleImplementation.inc').write_text(parked+'\n'+bindings+'\nnamespace RestingVehicle {\n'+capture+'\n'+seed+'\n}\n')
        (work/'PuncturedTyreImplementation.inc').write_text(puncture)
        (work/'MountSuspensionRestoreImplementation.inc').write_text(restore)
        (work/'PuncturedTyreRestoreImplementation.inc').write_text(block((ROOT/'Drivables.cpp').read_text(),'static void RestoreNodeRest('))
        for test in ['RestingVehicleAdapterHarness.cpp','PuncturedTyreHarness.cpp']:
            for variant,flags in [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]:
                binary=work/(variant+'-'+test[:-4])
                subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),'-I',str(work),str(ROOT/'tests'/test),'-o',str(binary)],check=True)
                result=subprocess.check_output([str(binary)],text=True);print(mode,test,variant,result.strip(),flush=True)
