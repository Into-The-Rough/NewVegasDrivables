"""Author the kart containers and measured race profiles without changing the fleet."""
import json
import math
import struct
from copy import deepcopy
from pathlib import Path
from add_formula_records import walk_records
from make_esp import update_metadata, build_esp
from make_go_kart_textures import COLOURS

ROOT=Path(__file__).resolve().parents[1]
PACK=ROOT/'mod/config/NewVegasDrivables/addons/racing.karts'
BASE=0x01000D00
HULK=BASE+8


def main():
    path=ROOT/'tools/esp_manifest.json';manifest=json.loads(path.read_text())
    records=[r for g in manifest['groups'] for r in walk_records(g)]
    containers=next(g['records'] for g in manifest['groups'] if g['signature']=='CONT')
    donor=next(r for r in containers if r['editor_id']=='DrvFormula')
    report=json.loads((ROOT/'assets/work/go_kart/build_report.json').read_text())
    lo=report['game_bounds']['minimum'];hi=report['game_bounds']['maximum']
    bounds=tuple(math.floor(v) for v in (-hi[1],lo[0],lo[2]))+tuple(math.ceil(v) for v in (-lo[1],hi[0],hi[2]))
    entries=[]
    for i,colour in enumerate([*COLOURS,'hulk']):
        form=BASE+i;edid='DrvGoKart'+colour.capitalize()
        existing=next((r for r in records if int(r['form_id'],16)==form),None)
        if existing and existing.get('editor_id')!=edid:raise ValueError(f'occupied form {form:08X}')
        r=deepcopy(donor);r['form_id']=f'{form:08X}';r['editor_id']=edid
        r['subrecords']=[{'type':'EDID','text':edid+'\0'},
            {'type':'OBND','hex':struct.pack('<6h',*bounds).hex()},
            {'type':'FULL','text':('Go-kart - '+colour.capitalize() if colour!='hulk' else 'Go-kart Wreck')+'\0'},
            {'type':'MODL','text':f'drivables\\go_kart\\go_kart_{colour}.nif\0'},
            deepcopy(next(s for s in donor['subrecords'] if s['type']=='DATA'))]
        entries.append(r)
    ids={r['form_id'] for r in entries};containers[:]=[r for r in containers if r['form_id'] not in ids]+entries
    containers.sort(key=lambda r:int(r['form_id'],16));update_metadata(manifest)
    path.write_text(json.dumps(manifest,indent='\t')+'\n')
    (ROOT/'dist/New Vegas Drivables.esm').write_bytes(build_esp(manifest))
    PACK.mkdir(parents=True,exist_ok=True)
    (PACK/'pack.ini').write_text('[Pack]\niFormatVersion=1\nsID=racing.karts\nsName=Racing Go-karts\nsRequiredPlugins=New Vegas Drivables.esm,FalloutNV.esm\n\n[Files]\nsVehicles=vehicles.ini\nsAnimations=driver.ini\nsAudio=audio.ini\nsParts=parts.ini\n')
    centres=report['wheel_centres'];radii=report['wheel_radii'];widths=report['wheel_half_widths']
    front=centres['WheelFL'];rear=centres['WheelRL']
    common={'sTemplate':'drivables:road-car-v1','sClass':'Go-kart',
        'sTagline':'Single-seat kart. Small engine, short wheelbase, tuned for the track.',
        'sDriverPack':'racing.karts:driver','sParts':'racing.karts:lamps','sAudioProfile':'racing.karts:engine',
        'sHulkID':f'New Vegas Drivables.esm|{HULK&0xFFFFFF:06X}',
        'bOneBody':1,'bHavokDrive':1,'bNodeWheels':1,'bCreatureAnims':0,'bSupportRide':1,
        'bOpenCab':1,'iNumCompanions':0,'bHasRadio':0,'bFuel':0,'bBoost':1,
        'fPower':.63,'fBoostPower':1.008,'fBoostDrain':25,'fBoostRecharge':10,'fBoostResume':25,'fBoostFov':5,
        'bTyrePop':1,'bGlassShatter':1,'bHoodDamage':0,'bDoorDamage':0,'bBumperDamage':0,
        'fMass':170,'fDynamicsFrontDistance':round(front[0],4),'fDynamicsRearDistance':round(-rear[0],4),
        'fDynamicsHalfTrack':round((front[1]+rear[1])/2,4),
        'fSuspensionHalfTrackF':round(front[1],4),'fSuspensionHalfTrackR':round(rear[1],4),'fDynamicsCGHeight':15,
        'wheelRadiusUnitF':round(radii['WheelFL'],4),'wheelRadiusUnitR':round(radii['WheelRL'],4),
        'wheelHalfWidthUnitF':round(widths['WheelFL'],4),'wheelHalfWidthUnitR':round(widths['WheelRL'],4),
        'restLengthF':round(radii['WheelFL'],4),'restLengthR':round(radii['WheelRL'],4),'WheelUpF':0,'WheelUpR':0,
        'WheelTravelUpF':2,'WheelTravelUpR':2,'WheelTravelDownF':2,'WheelTravelDownR':2,
        'WheelBumpStartF':1.5,'WheelBumpStartR':1.5,'springTravelF':2,'springTravelR':2,
        'springCompressionF':2,'springCompressionR':2,'springDroopF':2,'springDroopR':2,
        'fRideFrequencyHz':4.8,'fRideDampingRatio':.8,'fSprungLoadAuthority':.15,'fRollCentreDrop':.08,
        'fProbeFrontPosX':round(front[0],4),'fProbeFrontPosZ':round(front[2],4),
        'fProbeRearPosX':round(rear[0],4),'fProbeRear2PosX':round(rear[0]/2,4),'fProbeRearPosZ':round(rear[2],4),
        'fProbeHalfWidth':round(rear[1],4),'fProbeHeight':24,'fProbeDepthTolerance':20,
        'fDriverSeatFwd':-13.6,'fDriverSeatSide':0,'fDriverSeatZ':-20,
        'fSeatFwdOffset':-55,'fSeatZOffset':65,
        'fSeat1stFwd':-8.6,'fSeat1stZ':71.9,'fSeat1stCameraZOffset':0,'fExitSideOffset':85,
        'camDistMin':300,'camOffsetZ':-65,
        'fEngineTorque':28,'fBrakeTorque':550,'iGears':1,
        'bDirectDrive':1,'fFinalDrive':4,'fGearRatio1':2,'fReverseRatio':9,
        'fEngineIdleRPM':1800,'fEngineRedlineRPM':9500,'fTopSpeed':1750,'fReverseMax':180,
        'fDiffLock':1,'bTractionControl':1,'fGripHard':1.3,'fGripSoft':.85,'fGripMetal':.95,'fGripWood':1.0,
        'fTireCornerStiffnessF':14000,'fTireCornerStiffnessR':16000,
        'fSteerLateralG':1.1,'fSteerHighSpeedG':1.15,'SteerMax':30,'SteerMin':2,
        'fSteerBlendStart':6,'fSteerBlendEnd':22,'fRackInputRate':100,'fRackCenterRate':140,
        'fTireLoadSensitivity':.82,'fSuspensionLoadBlend':.15,'fDynamicsInertiaScale':1.1,
        'fHkTravelGain':1,'fHkHeaveGain':1,'fCargoLimit':0,'fRoadBase':-12,'fWindBase':-10,
        'bHasSndRoll':1,'bHasSndPitch':1,'bHasSndIdle':1,
        'sSndDoorEnter':'Data\\Sound\\fx\\drivables\\golfcart\\enter\\',
        'sSndDoorExit':'Data\\Sound\\fx\\drivables\\golfcart\\exit\\',
        'sSndHorn':'Data\\Sound\\fx\\drivables\\hotrod\\horn.wav',
        'sSndHornLoop':'Data\\Sound\\fx\\drivables\\hotrod\\horn_loop.wav',
        'sSndLightsOn':'Data\\Sound\\fx\\drivables\\foley\\lights\\hotrod\\on\\',
        'sSndLightsOff':'Data\\Sound\\fx\\drivables\\foley\\lights\\hotrod\\off\\',
        'sSndChassisCrashFolder':'Data\\Sound\\fx\\drivables\\foley\\crashes\\medium\\'}
    blocks=[]
    for i,colour in enumerate(COLOURS):
        values=dict(common,sForm=f'New Vegas Drivables.esm|{(BASE+i)&0xFFFFFF:06X}',sPrompt='Drive '+colour.capitalize()+' Go-kart')
        blocks.append('[Vehicle '+colour+']\n'+'\n'.join(f'{k}={v}' for k,v in values.items()))
    (PACK/'vehicles.ini').write_text('\n\n'.join(blocks)+'\n')
    blocks=[]
    for i,side in enumerate(('L','R')):
        y=24 if side=='L' else -24
        blocks.append(f'[RearLamp {side.lower()}]\niSlot={i}\nsParts=racing.karts:lamps\nsBrakeGlow=BrakeLights{side}\nsReverseGlow=ReverseLights{side}\nsBrakeParent=BrakeLights\nsReverseParent=ReverseLights\nsDeadBrake=DeadBrakeLights{side}\nsDeadReverse=DeadReverseLights{side}\nvMinimum=-68,{y-4},14\nvMaximum=-64,{y+4},20\n')
    (PACK/'parts.ini').write_text('\n'.join(blocks))
    print('eight kart containers 000D00-000D07, wreck 000D08; measured profiles authored')


if __name__=='__main__':main()
