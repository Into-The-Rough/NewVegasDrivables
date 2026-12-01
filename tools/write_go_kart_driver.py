"""Register the fitted kart clips with their measured KF durations."""
from pathlib import Path
from pyffi.formats.nif import NifFormat
ROOT=Path(__file__).resolve().parents[1]
FOLDER='characters/_male/idleanims/drivables/car_pack/go_kart'
GROUPS={'Idle':'Driver_Idle','SteerLStart':'Steer_45_Left_Start','SteerLLoop':'Steer_45_Left_Loop',
        'SteerLEnd':'Steer_45_Left_End','SteerRStart':'Steer_45_Right_Start','SteerRLoop':'Steer_45_Right_Loop',
        'SteerREnd':'Steer_45_Right_End','ReverseStart':'DriveReverse_Start','ReverseLoop':'DriveReverse_Loop',
        'ReverseEnd':'DriveReverse_End','Brake':'Heavy_Brake_Reaction','Ignition':'KeyStart','Horn':'Horn_Press'}

def main():
    lines=['[DriverPack driver]','sFolder='+FOLDER.replace('/','\\')]
    for group,clip in GROUPS.items():
        name='SpecialIdle_DrvCar_'+clip+'.kf';data=NifFormat.Data()
        with (ROOT/'mod/meshes'/FOLDER/name).open('rb') as f:data.read(f)
        sequence=data.roots[0];duration=sequence.stop_time-sequence.start_time
        assert duration>0 and sequence.num_controlled_blocks==54,(name,duration,sequence.num_controlled_blocks)
        lines.extend(['s'+group+'Path='+name,'f'+group+'Seconds='+format(duration,'.7g')])
    (ROOT/'mod/config/NewVegasDrivables/addons/racing.karts/driver.ini').write_text('\n'.join(lines)+'\n')

if __name__=='__main__':main()
