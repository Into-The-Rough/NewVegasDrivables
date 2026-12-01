"""Run the production contact module with sampled shipped poses and replace only engine boundaries."""
import gzip,json,subprocess,re
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
BUILD=ROOT/'build/hoof-contact-tests';BUILD.mkdir(exist_ok=True)
source=(ROOT/'drivables/HorseHoofContact.cpp').read_text()
source=re.sub(r'^#include.*\n','',source,flags=re.M)
(BUILD/'production.inc').write_text(source)
core=(ROOT/'Drivables.cpp').read_text()
a=core.index('\tint MaterialSurfaceType(int material)');b=core.index('\n\t}',a)+3
(BUILD/'material.inc').write_text(core[a:b])
materials=json.loads((ROOT/'docs/horse-hoof-research/material-regression.json').read_text())
(BUILD/'native-material.inc').write_text('static const int nativeMaterials[] = {'+','.join(map(str,materials['footstep_table']))+'};\n')
samples=json.load(gzip.open(ROOT/'docs/horse-hoof-research/samples.json.gz'))
profiles=json.loads((ROOT/'docs/horse-hoof-research/contact-windows.json').read_text())
samples.update(json.load(gzip.open(ROOT/'docs/horse-footwork/samples.json.gz')))
profiles += json.loads((ROOT/'docs/horse-footwork/contact-windows.json').read_text())
rows=[]
for p in profiles:
 data=samples[p['name']]['rows']
 rows.append('{'+','.join('{'+','.join('{'+','.join(f'{v:.6f}f' for v in r[n]['sole'])+'}' for n in r)+'}' for r in data)+'}')
(BUILD/'samples.inc').write_text('static const float poses[][240][4][3] = {\n'+',\n'.join(rows)+'\n};')
for flags in [['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']]:
 subprocess.run(['g++','-std=c++17',*flags,'-I'+str(ROOT),'-I'+str(BUILD),str(ROOT/'tests/HorseHoofContactHarness.cpp'),'-o',str(BUILD/'test')],check=True)
 subprocess.run([str(BUILD/'test')],check=True)
