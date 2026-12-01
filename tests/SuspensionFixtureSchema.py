"""Translate bank storage paths for pre-existing fixtures with intentionally flat fake banks.

Only storage spelling is adapted. Full-owner replay uses the real nested states.
Frozen algorithms, fixture inputs, call ordering and assertions are untouched.
"""
from pathlib import Path
import re
import subprocess
ROOT=Path(__file__).resolve().parents[1]
BASE='98e05d6b4898782d79197ddc6a0cba275f482dba'
STATE=subprocess.check_output(['git','show',BASE+':drivables/CoreState.h'],cwd=ROOT,text=True)
def block(text, signature):
    start=text.index(signature)
    end,depth=text.index('{',start)+1,1
    while depth:
        depth+=(text[end]=='{')-(text[end]=='}');end+=1
    return text[start:end]
MEMBERS={owner:re.findall(r'^\s*(?:float|bool|UInt32|UInt8\*|NodeRest|DrivingDynamics::ContactReleaseGrace) (\w+)',block((ROOT/'drivables'/header).read_text(),'struct State\n'),re.M)
         for owner,header in [('springs','SuspensionSpringState.h'),('mountSuspension','MountSuspension.h')]}
MEMBERS['mountSuspension'].append('restingLeanY')
MEMBERS.update({'roadSupport': ['rideRawF', 'rideRawR', 'rideRest', 'rideFallback', 'zConst', 'hkRightedRecalibrate', 'hkRightedGap', 'hkRightedRestFrames'], 'wheelSurfaceRuntime': ['surfaceMemory', 'aggregateSurfaceMemory', 'wheelSurface', 'wheelMaterial', 'wheelMu', 'surface'], 'contacts': ['recoveryGroundFrame']})
MEMBERS.update({'drivetrain': ['rpm', 'gear', 'clutch', 'driveWheelMS', 'torqueNorm', 'tireLoadFront', 'tireLoadLeft', 'tireUseFront', 'tireUseRear'], 'planarMotion': ['fvWX', 'fvWY', 'speed', 'prevSpeedCmd'], 'chassisPresentation': ['fCarPitch', 'fCarRoll']})
MOUNT=MEMBERS['mountSuspension']
SPRINGS=MEMBERS['springs']
def owned_bank_schema(text):
    for owner,fields in MEMBERS.items():
        for field in fields:
            text=re.sub(r'\bs_'+field+r'\b','s_cur->'+owner+'.'+field,text)
            text=re.sub(r'(\b(?:s_cur|bank|b)->|\bslot\.bank\.)'+field+r'\b',r'\1'+owner+'.'+field,text)
    return text
def legacy_bank_schema(text, owners=None):
    for owner,fields in MEMBERS.items():
        if owners is not None and owner not in owners:continue
        for field in fields:
            old='s_'+field if re.search(r'^#define s_'+field+r' ',STATE,re.M) else 's_cur->'+field
            text=text.replace('s_cur->'+owner+'.'+field,old)
            text=re.sub(r'(\.|->)'+owner+r'\.'+field+r'\b',r'\1'+field,text)
    text=text.replace('DeckOllie::Winding(s_cur->deckRide.ollie)','s_cur->deckWinding')
    text=text.replace('s_cur->deckRide.motion','s_cur->deck')
    text=text.replace('s_cur->deckRide.flipTime','s_cur->deckFlipTime')
    text=text.replace('s_cur->deckRide.manualTime','s_cur->deckManualTime')
    text=text.replace('s_cur->deckRide.slideTime','s_cur->deckSlideTime')
    return text
def legacy_bank_macros(text):
    for owner,fields in MEMBERS.items():
        for field in fields:
            match=re.search(r'^#define s_'+field+r' .+$',STATE,re.M)
            if match and not re.search(r'^#define s_'+field+r' ',text,re.M):text+='\n'+match.group()
    return text
