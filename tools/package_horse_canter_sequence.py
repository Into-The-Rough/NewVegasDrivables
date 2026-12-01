"""Validate and package the continuous canter comparison for local viewing."""
import configparser
import gzip
import hashlib
import json
import math
import subprocess
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'build/horse-canter-sequence'
OUTPUT = ROOT / 'docs/horse-canter-sequence'
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'


def local(path):
    return Path('/mnt') / path[0].lower() / path[3:].replace('\\', '/') if path[1:2] == ':' else Path(path)


def profile(path):
    config = configparser.ConfigParser(interpolation=None, strict=False)
    config.read(path)
    return dict(config['Vehicle21'])


def validate(report):
    installed = Path('/mnt/d/Modding/VNV/mods/New Vegas Drivables')
    for entry in report['inputs']:
        path = local(entry['path'])
        if path == ROOT / 'config/NewVegasDrivables.ini':
            assert profile(path) == report['vehicle21_profile'], 'horse profile changed'
            assert profile(installed / 'config/NewVegasDrivables.ini') == report['vehicle21_profile'], 'deployed horse profile differs'
        else:
            assert hashlib.sha256(path.read_bytes()).hexdigest() == entry['sha256'], f'changed input: {path}'
        if path.is_relative_to(ROOT / 'mod'):
            assert path.read_bytes() == (installed / path.relative_to(ROOT / 'mod')).read_bytes(), f'deployed asset differs: {path}'
    current, study = report['variants']['current'], report['variants']['study']
    assert len(current) == len(study) == 811, 'full 60 Hz sequence required'
    summaries = {}
    for variant, rows in report['variants'].items():
        maximum_length_change = 0
        for index, row in enumerate(rows):
            assert row['frame'] == index
            assert row['path'] == current[index]['path'], 'comparison paths differ'
            assert all(-1e-7 <= weight <= 1+1e-7 for weight in row['weights'])
            assert abs(sum(row['weights'])-1) < 1e-6
            for name, lengths in row['limb_lengths'].items():
                for a, b in zip(lengths, current[index]['limb_lengths'][name]):
                    maximum_length_change = max(maximum_length_change, abs(a-b))
        probes = []
        for probe in report['loop_probe'][variant]:
            before, centre, after = probe['points']
            dt = probe['dt']
            errors = {name: math.dist([(after[name][a]-centre[name][a])/dt for a in range(3)],
                                     [(centre[name][a]-before[name][a])/dt for a in range(3)]) for name in centre}
            probes.append({'dt': dt, 'maximum_velocity_change': max(errors.values()), 'per_landmark': errors})
        summaries[variant] = {'maximum_lateral_pelvis_offset': max(abs(row['pelvis_saddle_local'][2]) for row in rows),
            'maximum_sole_tread_residual': max(max(row['sole_tread_error'].values()) for row in rows),
            'minimum_horse_body_clearance': min(min(row['horse_body_clearance'].values()) for row in rows),
            'maximum_limb_length_change': maximum_length_change, 'wrap_velocity': probes}
    assert summaries['study']['maximum_limb_length_change'] < .002, 'native limb lengths changed'
    assert summaries['study']['minimum_horse_body_clearance'] > 0, 'study body penetration'
    #these are explicit study limits, not universal riding tolerances
    assert summaries['study']['maximum_sole_tread_residual'] < 1, 'blending loses the fitted tread support'
    assert summaries['study']['maximum_lateral_pelvis_offset'] < .5, 'curve blend loses the centred seat'
    assert summaries['study']['wrap_velocity'][0]['maximum_velocity_change'] < .5*summaries['current']['wrap_velocity'][0]['maximum_velocity_change']
    return summaries


def movie():
    labels = ('Current policy | offline model', 'Canter study | fitted clips, continuous weights')
    filters = '[0:v][1:v]hstack,pad=iw:ih+44:0:44:color=0x131d2a'
    for index, label in enumerate(labels):
        filters += f",drawtext=fontfile={FONT}:text='{label}':x={index*800+16}:y=12:fontsize=20:fontcolor=white"
    subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y', '-framerate', '60',
                    '-i', str(SOURCE / 'current/%04d.png'), '-framerate', '60', '-i', str(SOURCE / 'study/%04d.png'),
                    '-filter_complex', filters, '-frames:v', '810', '-c:v', 'libx264', '-crf', '21', '-preset', 'fast',
                    '-pix_fmt', 'yuv420p', '-movflags', '+faststart', str(OUTPUT / 'comparison.mp4')], check=True)
    for frame, name in ((0, 'poster'), (320, 'turn')):
        canvas = Image.new('RGB', (1600, 724), '#131d2a')
        draw = ImageDraw.Draw(canvas)
        font = ImageFont.truetype(FONT, 20)
        for index, variant in enumerate(('current', 'study')):
            canvas.paste(Image.open(SOURCE / variant / f'{frame:04}.png').convert('RGB'), (index*800, 44))
            draw.text((index*800+16, 10), labels[index], font=font, fill='white')
        canvas.save(OUTPUT / (name+'.jpg'), quality=91)


def main():
    report = json.loads((SOURCE / 'report.json').read_text())
    summaries = validate(report)
    OUTPUT.mkdir(parents=True, exist_ok=True)
    archive = json.dumps(report, separators=(',', ':')).encode()
    (OUTPUT / 'samples.json.gz').write_bytes(gzip.compress(archive, mtime=0))
    (OUTPUT / 'validation.json').write_text(json.dumps({'variants': summaries, 'horse_repair_audit': report['horse_repair_audit'],
        'inputs': report['inputs'], 'limits': ['Numerical study checks, not game validation.',
        'Whole boot/tack containment and rein/body collisions are not certified.',
        'Native slot ownership, time-sync markers, lifecycle and plugin interaction remain integration gates.']}, indent=2)+'\n')
    movie()
    rows = report['variants']
    timeline = [[round(c['time'], 4), round(c['path'][0], 3), round(c['path'][1], 3), round(c['heading'], 5), c['steer'],
                 round(c['yaw_rate'], 3), round(c['weights'][2]-c['weights'][1], 4),
                 round(s['weights'][2]-s['weights'][1], 4)] for c, s in zip(rows['current'], rows['study'])]
    (OUTPUT / 'timeline.js').write_text('const samples='+json.dumps(timeline, separators=(',', ':'))+';\n')
    before, after = summaries['current'], summaries['study']
    page = '''<!doctype html><html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Canter — turns and recovery</title><style>
:root{color-scheme:dark;font:17px/1.5 system-ui,sans-serif;background:#101720;color:#e5ecf3}body{max-width:1400px;margin:auto;padding:26px}
h1{font-size:clamp(28px,4vw,44px);line-height:1.12}h2{font-size:24px}p{max-width:1050px;color:#c1cdd9}a{color:#9ac7ff}video,img{width:100%;border-radius:8px}
button{padding:9px 15px;background:#28394c;border:1px solid #57718b;color:white;border-radius:5px;cursor:pointer}button[aria-pressed=true]{background:#306895}
.controls{display:flex;gap:10px;align-items:center;flex-wrap:wrap;margin:16px 0}.charts{display:grid;grid-template-columns:1fr 350px;gap:22px}canvas{width:100%;height:220px;background:#16212e;border-radius:8px}
.facts{display:flex;flex-wrap:wrap;gap:28px;padding:20px 0}.facts strong{font-size:26px;display:block}.note{border-left:3px solid #b49153;padding-left:16px}small{color:#9cafc1}@media(max-width:850px){.charts{grid-template-columns:1fr}}
</style><body><small>Offline design comparison · 13.5 seconds · 60 samples/second</small>
<h1>Canter through gentle turns,<br>reversals and recovery.</h1>
<p>Both halves follow exactly the same path from the production steering code. The left models the current discrete curve selection and timed crossfades.
The right uses the approved posture direction, a centred seat, fitted clip blending and a localized loop repair.</p>
<p class="note">This is an authoring comparison, not game footage. The baseline models phase carry and a ⅔-second curve crossfade with deferred requests;
it does not reproduce every native scheduling detail. The study uses three pre-fitted rider clips, with no post-blend rider IK.</p>
<video id="ride" controls playsinline preload="metadata" poster="poster.jpg" src="comparison.mp4"></video>
<div class="controls"><button id="restart">Play from start</button><button data-rate="1" aria-pressed="true">Normal speed</button>
<button data-rate="0.5" aria-pressed="false">Half speed</button><button data-rate="0.25" aria-pressed="false">Quarter speed</button><span id="state"></span></div>
<div class="charts"><div><small>Turn request · actual yaw · visible curve weight</small><canvas id="weights" width="1000" height="220" aria-label="Steering and curve-weight timeline"></canvas>
<small>Dashed grey: request · gold: actual yaw / cap · red: current curve weight · teal: study curve weight</small></div>
<div><small>Shared path — the point follows video playback</small><canvas id="path" width="350" height="220" aria-label="Top-down shared riding path"></canvas></div></div>
''' + f'''<div class="facts"><div><strong>{before['maximum_lateral_pelvis_offset']:.2f} → {after['maximum_lateral_pelvis_offset']:.2f}</strong><small>Maximum lateral seat offset, game units</small></div>
<div><strong>{before['wrap_velocity'][0]['maximum_velocity_change']:.0f} → {after['wrap_velocity'][0]['maximum_velocity_change']:.0f}</strong><small>Maximum straight-loop velocity change, units/s at 60 Hz</small></div>
<div><strong>{after['maximum_sole_tread_residual']:.2f}</strong><small>Maximum study foot-contact residual after blending</small></div></div>''' + '''
<h2>What changed</h2><p>Gentle corrections now receive a gentle curve pose. Stronger bends build from the horse's actual turning rate; reversals pass through straight.
The pelvis remains centred while the limbs and torso balance. Leathers are shortened by 16 units and moved outward by 7 per side; the knee hints follow the saddle frame.
The wrap correction covers the final and first authored frame intervals, preserving the rest of the stride.</p>
<p>The horse and rider anchors are sampled at 120 Hz for ordinary clip interpolation. That is an authoring choice, not a game frame-rate fix.
The reins are prototype curves attached to bit and hand landmarks, without simulated tension or certified collision clearance.</p>
<img loading="lazy" src="turn.jpg" alt="Current policy and study during a sustained canter turn">
<h2>Before this becomes a game change</h2><p>Native sequence weights are available. The engine's time-sync partner also requires matching <code>m:</code> keys;
the installed canter clips lack them. Sequence ownership, cancellation, weapon/action layers and kNVSE interaction still need an engine implementation and verification.
The loop repair changes a rear-hoof landmark by up to about 4.4 units near the wrap, so grounded hoof contact must be reviewed before final export.</p>
<p><a href="../HORSE_CANTER_SEQUENCE.md">Design and native feasibility notes</a> · <a href="validation.json">Validation and input identities</a> ·
<a href="samples.json.gz">Full measurements</a> · <a href="../horse-riding-motion/previews/index.html">Earlier posture studies</a></p>
<script src="timeline.js"></script><script>
const video=document.querySelector('#ride'),curve=document.querySelector('#weights'),path=document.querySelector('#path');
const cap=60*(1-(1-.55)*336/708.75);
function draw(){const s=samples[Math.min(samples.length-1,Math.round(video.currentTime*60))];
document.querySelector('#state').textContent=`${video.currentTime.toFixed(2)} s · ${s[4]===0?'Release / straight':(s[4]>0?'Right':'Left')+' '+Math.round(Math.abs(s[4])*100)+'%'} · ${s[5].toFixed(1)}°/s`;
let c=curve.getContext('2d'),w=curve.width,h=curve.height;c.clearRect(0,0,w,h);const x=t=>30+t/13.5*(w-45),y=v=>h/2-v*(h/2-28);
c.strokeStyle='#415269';c.lineWidth=1;[-1,0,1].forEach(v=>{c.beginPath();c.moveTo(30,y(v));c.lineTo(w,y(v));c.stroke()});
[[4,'#82909c',true,1],[5,'#dcb76d',false,cap],[6,'#e77e85',false,1],[7,'#57d7c3',false,1]].forEach(([i,color,dashed,scale])=>{
c.strokeStyle=color;c.lineWidth=2;c.setLineDash(dashed?[5,5]:[]);c.beginPath();samples.forEach((r,n)=>n?c.lineTo(x(r[0]),y(r[i]/scale)):c.moveTo(x(r[0]),y(r[i]/scale)));c.stroke()});
c.setLineDash([]);c.strokeStyle='#fff';c.beginPath();c.moveTo(x(video.currentTime),15);c.lineTo(x(video.currentTime),h-10);c.stroke();c.fillStyle='#9cafc1';c.font='12px system-ui';c.fillText('right',1,16);c.fillText('left',1,h-8);
c=path.getContext('2d');w=path.width;h=path.height;c.clearRect(0,0,w,h);const xs=samples.map(r=>r[1]),ys=samples.map(r=>r[2]);const minx=Math.min(...xs),maxx=Math.max(...xs),miny=Math.min(...ys),maxy=Math.max(...ys);
const scale=Math.min((w-40)/(maxx-minx||1),(h-30)/(maxy-miny||1));const px=v=>w/2+(v-(minx+maxx)/2)*scale,py=v=>h-15-(v-miny)*scale;
c.strokeStyle='#71889b';c.lineWidth=3;c.beginPath();samples.forEach((r,n)=>n?c.lineTo(px(r[1]),py(r[2])):c.moveTo(px(r[1]),py(r[2])));c.stroke();
c.fillStyle='#57d7c3';c.beginPath();c.arc(px(s[1]),py(s[2]),5,0,2*Math.PI);c.fill();c.strokeStyle='#fff';c.beginPath();c.moveTo(px(s[1]),py(s[2]));c.lineTo(px(s[1])+Math.sin(s[3])*12,py(s[2])-Math.cos(s[3])*12);c.stroke();}
function tick(){draw();if(!video.paused&&!video.ended)requestAnimationFrame(tick)}video.addEventListener('play',tick);video.addEventListener('seeked',draw);video.addEventListener('timeupdate',draw);
document.querySelector('#restart').onclick=()=>{video.currentTime=0;video.play()};document.querySelectorAll('[data-rate]').forEach(b=>b.onclick=()=>{video.playbackRate=Number(b.dataset.rate);document.querySelectorAll('[data-rate]').forEach(other=>other.setAttribute('aria-pressed',String(other===b)))});draw();
</script></body></html>'''
    (OUTPUT / 'index.html').write_text(page)
    print(json.dumps(summaries, indent=2))
    print(OUTPUT / 'index.html')


if __name__ == '__main__':
    main()
