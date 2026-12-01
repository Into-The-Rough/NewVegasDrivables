"""Package synchronized offline comparisons for local browser review."""
import argparse
import json
import subprocess
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'


def movie(inputs, labels, frames, output):
    command = ['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y']
    for path in inputs:
        command.extend(['-framerate', '60', '-i', str(path / '%03d.png')])
    filters = ''.join(f'[{index}:v]' for index in range(len(inputs)))
    filters += f'hstack=inputs={len(inputs)},pad=iw:ih+44:0:44:color=0x131d2a'
    for index, label in enumerate(labels):
        filters += f",drawtext=fontfile={FONT}:text='{label}':x={index * 720 + 18}:y=12:fontsize=21:fontcolor=white"
    filters += f',loop=loop=11:size={frames}:start=0,setpts=N/(60*TB)'
    command.extend(['-filter_complex', filters, '-an', '-c:v', 'libx264', '-preset', 'fast', '-crf', '22',
                    '-pix_fmt', 'yuv420p', '-movflags', '+faststart', str(output)])
    subprocess.run(command, check=True)


def plate(inputs, labels, output):
    canvas = Image.new('RGB', (720 * len(inputs), 684), '#131d2a')
    draw = ImageDraw.Draw(canvas)
    font = ImageFont.truetype(FONT, 21)
    for index, (path, label) in enumerate(zip(inputs, labels)):
        canvas.paste(Image.open(path).convert('RGB'), (720 * index, 44))
        draw.text((720 * index + 18, 10), label, font=font, fill='white')
    canvas.save(output, quality=90)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--source', type=Path, default=ROOT / 'build/horse-riding-motion/studies')
    parser.add_argument('--output', type=Path, default=ROOT / 'docs/horse-riding-motion/previews')
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    evidence = json.loads((args.output.parent / 'study-validation.json').read_text())
    checks = {entry['gait'].lower(): entry for entry in evidence['checks']}
    samples = args.output.parent / 'study-samples'
    samples.mkdir(exist_ok=True)
    for gait in checks:
        report = json.loads((args.source / gait / 'report.json').read_text())
        (samples / (gait + '.json')).write_text(json.dumps(report, separators=(',', ':')) + '\n')
    sections = []
    for gait in ('canter', 'gallop', 'sprint'):
        report = json.loads((args.source / gait / 'report.json').read_text())
        labels = [gait.title() + ' | Current assets', gait.title() + ' | Posture study']
        for view in ('side', 'rear'):
            inputs = [args.source / gait / variant / view for variant in ('current', 'study')]
            movie(inputs, labels, report['frame_count'], args.output / f'{gait}-{view}.mp4')
            plate([path / '000.png' for path in inputs], labels, args.output / f'{gait}-{view}.jpg')
        plate([args.source / gait / variant / 'front/000.png' for variant in ('current', 'study')],
              labels, args.output / f'{gait}-front.jpg')
        stats = checks[gait]['variants']
        before, after = stats['current'], stats['study']
        sections.append(f'''<section id="{gait}"><h2>{gait.title()}</h2>
<p>Mean forward torso angle: {before['torso_forward_mean_degrees']:.1f}° → {after['torso_forward_mean_degrees']:.1f}°.
Left knee flexion: {before['left_knee_min_degrees']:.1f}° → {after['left_knee_min_degrees']:.1f}–{after['left_knee_max_degrees']:.1f}° across the stride.</p>
<video controls loop muted playsinline preload="metadata" poster="{gait}-side.jpg" src="{gait}-side.mp4"></video>
<details><summary>Rear motion and front contact view</summary>
<video controls loop muted playsinline preload="none" poster="{gait}-rear.jpg" src="{gait}-rear.mp4"></video>
<img loading="lazy" src="{gait}-front.jpg" alt="Current and study front views"></details></section>''')
    turn_inputs = [args.source / gait / 'current/rear' for gait in ('canterleft', 'canter', 'canterright')]
    turn_labels = ['Current canter left', 'Current straight canter', 'Current canter right']
    counts = {json.loads((args.source / gait / 'report.json').read_text())['frame_count']
              for gait in ('canterleft', 'canter', 'canterright')}
    if len(counts) != 1:
        raise ValueError('curve durations differ; cannot compare them at a common playback speed')
    movie(turn_inputs, turn_labels, counts.pop(), args.output / 'current-curves.mp4')
    plate([path / '000.png' for path in turn_inputs], turn_labels, args.output / 'current-curves.jpg')
    page = '''<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Horse riding — motion studies</title><style>
:root{color-scheme:dark;font:17px/1.55 system-ui,sans-serif;background:#101720;color:#e8edf3}body{max-width:1200px;margin:auto;padding:28px}
h1{font-size:clamp(28px,4vw,46px);line-height:1.1;margin-bottom:16px}h2{font-size:27px;margin-bottom:4px}p{max-width:950px;color:#c4ced9}
nav,.controls{display:flex;gap:12px;flex-wrap:wrap;margin:20px 0}a{color:#8ebef3}section{margin:46px 0}
video,img{width:100%;height:auto;border-radius:8px;background:#25303c}button{padding:9px 15px;border:1px solid #506479;border-radius:6px;background:#253346;color:white;cursor:pointer}
button[aria-pressed=true]{background:#376fa6}small{color:#a8b6c7}details{margin-top:15px}summary{cursor:pointer;margin-bottom:12px}.note{border-left:3px solid #b89453;padding-left:16px}
</style><body><small>26 September 2026 · Offline authoring studies · 60 samples/second</small>
<h1>More supported riding,<br>with a distinct posture for each pace.</h1>
<p>Current assets are on the left; the study is on the right. Each pair shares one video, so playback and scrubbing stay synchronized.
The horse clips and pace are identical. The study changes the rider and fits the stirrup leathers to the native body.</p>
<p class="note">These are design comparisons, not game footage. The studies shorten the leathers by 16 game units and move each tread outward by 5.
Feet meet the measured tread surfaces; knees articulate; the pelvis absorbs 15% of the saddle's vertical stroke. Canter gains 13° of hip fold,
gallop 3°, and sprint keeps its fold. Existing hand paths are targets; gallop and sprint reach limits leave up to 0.37 and 0.76 units of wrist error. Arms and reins need a separate fit.</p>
<nav><a href="#canter">Canter</a><a href="#gallop">Gallop</a><a href="#sprint">Sprint</a><a href="#turns">Current turns</a><a href="../study-validation.json">Measurements</a><a href="../../HORSE_RIDING_STUDIES.md">Study notes</a></nav>
<div class="controls" aria-label="Playback speed"><button data-rate="1" aria-pressed="true">Normal speed</button><button data-rate="0.5" aria-pressed="false">Half speed</button><button data-rate="0.25" aria-pressed="false">Quarter speed</button><button id="pause">Pause all</button></div>
''' + '\n'.join(sections) + '''
<section id="turns"><h2>Current turn placement</h2><p>Settled left, straight and right canter clips with the current saddle attachment.
This isolates pose placement: the horse stays at a fixed world heading. It does not simulate steering input, path curvature or native crossfades.</p>
<video controls loop muted playsinline preload="metadata" poster="current-curves.jpg" src="current-curves.mp4"></video></section>
<section><h2>What this establishes</h2><p>The imported saddle matrix agrees with an independent NIF reader. Inputs match installed assets and configuration.
Saved Blender actions reproduce the measured poses. Joint lengths are preserved, and the sampled study pelvis/thigh/calf vertices clear the horse body.
Two sole landmarks meet each tread throughout the cycle.</p>
<p>That does not establish final animation quality. Loop velocity changes remain visible in the measurements; heel/tack contact, reins, clothing variants,
transitions and real turning need further work. Native phase scheduling, terrain response and presented frame timing still require an in-game comparison run.</p></section>
<script>const videos=[...document.querySelectorAll('video')];document.querySelectorAll('[data-rate]').forEach(button=>button.onclick=()=>{
videos.forEach(v=>v.playbackRate=Number(button.dataset.rate));document.querySelectorAll('[data-rate]').forEach(b=>b.setAttribute('aria-pressed',String(b===button)))});
document.querySelector('#pause').onclick=()=>videos.forEach(v=>v.pause());</script></body></html>'''
    (args.output / 'index.html').write_text(page)
    print(args.output / 'index.html')


if __name__ == '__main__':
    main()
