"""Encode the completed offline KF readback renders and preserve portable posters."""
import hashlib
import json
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/horse-affinity'
VARIANTS = ('vanilla_male', 'vanilla_female', 'combat_armour_male')
VIEWS = ('side', 'front', 'three-quarter', 'contact')
CANCELLATIONS = ('0.25', '0.75', '1.25', '2', '3')


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def inspect(path):
    result = subprocess.run(['ffprobe', '-v', 'error', '-select_streams', 'v:0',
        '-show_entries', 'stream=codec_name,width,height,pix_fmt,r_frame_rate,nb_frames,duration',
        '-of', 'json', str(path)], check=True, capture_output=True, text=True)
    streams = json.loads(result.stdout)['streams']
    if len(streams) != 1:
        raise ValueError(f'expected one video stream: {path}')
    stream = streams[0]
    if (stream['codec_name'] != 'h264' or stream['pix_fmt'] != 'yuv420p'
            or stream['r_frame_rate'] != '30/1' or int(stream['nb_frames']) != 120
            or abs(float(stream['duration']) - 4) > 0.00001):
        raise ValueError(f'expected 120-frame four-second H.264/YUV420 video: {path}: {stream}')
    return stream


def main():
    for program in ('ffmpeg', 'ffprobe'):
        if shutil.which(program) is None:
            raise FileNotFoundError(program)
    dependencies = [WORK / 'contact-authoring.json', WORK / 'contact-left.blend',
                    WORK / 'exports/NuzzleHorse_L.kf', WORK / 'exports/SpecialIdle_DrvHorse_Nuzzle_L.kf']
    latest = max(path.stat().st_mtime for path in dependencies)
    expected = []
    for variant in VARIANTS:
        directory = WORK / 'review' / variant
        expected += [directory / view / f'{frame:03}.png' for view in VIEWS for frame in range(121)]
        expected += [directory / ('cancel-' + time) / f'{frame:02}.png'
                     for time in CANCELLATIONS for frame in range(7)]
        expected.append(directory / 'bareback.png')
    invalid = [str(path.relative_to(ROOT)) for path in expected
               if not path.is_file() or path.stat().st_mtime < latest]
    if invalid:
        raise ValueError(f'{len(invalid)} missing or stale review frames; first: {invalid[0]}')
    report = {'scope': 'offline native KF reimport preview; visual acceptance pending',
              'inputs': {path.relative_to(ROOT).as_posix(): digest(path) for path in dependencies},
              'fps': 30, 'seconds': 4, 'encoded_frame_range': [0, 119],
              'closing_pose_frame': 120, 'poster_frame': 51, 'clips': []}
    for variant in VARIANTS:
        directory = WORK / 'review' / variant
        for view in VIEWS:
            output = directory / (view + '.mp4')
            subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y',
                '-framerate', '30', '-start_number', '0', '-i', str(directory / view / '%03d.png'),
                '-frames:v', '120', '-an', '-c:v', 'libx264', '-preset', 'medium',
                '-crf', '19', '-pix_fmt', 'yuv420p', '-map_metadata', '-1',
                '-movflags', '+faststart', str(output)], check=True)
            poster = directory / (view + '.png')
            shutil.copy2(directory / view / '051.png', poster)
            entry = {'path': output.relative_to(ROOT).as_posix(), 'sha256': digest(output),
                     'poster': poster.relative_to(ROOT).as_posix(), 'poster_sha256': digest(poster),
                     'video': inspect(output)}
            report['clips'].append(entry)
            print(f'Encoded {variant}/{view}: 120 frames, 4 seconds', flush=True)
    if any(digest(ROOT / path) != value for path, value in report['inputs'].items()):
        raise ValueError('authoring/export revision changed while encoding')
    report['stills'] = {path.relative_to(ROOT).as_posix(): digest(path)
                       for path in expected if path.parent.name.startswith('cancel-') or path.name == 'bareback.png'}
    (WORK / 'review/media-manifest.json').write_text(json.dumps(report, indent=2) + '\n')
    print('Validated 12 videos, 12 posters, 15 cancellation strips and 3 bareback views.')


if __name__ == '__main__':
    main()
