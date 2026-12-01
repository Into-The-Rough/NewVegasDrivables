import ast
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'assets/source/horse-command-wheel'
WORK = ROOT / 'assets/work/horse-petting'
OUTPUT = ROOT / 'mod/textures/interface/drivables/horsewheel'


def main():
    tree = ast.parse((ROOT / 'tools/build_horse_command_icons.py').read_text())
    shapes = next(ast.literal_eval(n.value) for n in tree.body if isinstance(n,ast.Assign)
        and any(isinstance(t,ast.Name) and t.id=='SHAPES' for t in n.targets))
    horse = shapes['horse_head'][1]
    for state, opacity in [('off','.65'),('on','1')]:
        svg = f'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 512">
<g fill="white" opacity="{opacity}">
<path transform="translate(8 124) scale(.64)" d="{horse}"/>
<path d="M370 176 C350 153 310 124 310 98 C310 61 353 51 370 79 C388 51 433 61 433 98 C433 126 394 156 370 176 Z"/>
<path d="M94 84 Q88 73 95 67 Q102 61 110 68 L185 120 L212 129 Q220 113 234 120 L269 143 Q277 156 263 168 L228 174 Q217 173 205 164 L155 135 L94 101 Q85 94 94 84 Z"/>
</g></svg>'''
        path = SOURCE / f'pet_{state}.svg'
        path.write_text(svg)
        png = WORK / f'pet_{state}.png'
        subprocess.run(['convert','-background','none',str(path),'-resize','512x512',str(png)],check=True)
        win = lambda p: subprocess.check_output(['wslpath','-w',str(p)],text=True).strip()
        subprocess.run(['/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe',
            '-nologo','-y','-dx9','-m','0','-f','BC3_UNORM','-sepalpha','-o',win(OUTPUT),win(png)],check=True)


if __name__=='__main__':
    main()
