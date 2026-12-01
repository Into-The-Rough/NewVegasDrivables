"""Finish the tread/ring mesh around the already fitted native boots."""
import json
import sys
from pathlib import Path
from types import SimpleNamespace

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from horse_motion_import import install
from render_horse_canter_sequence import prepare

FIT={'tread_slope':.3,'tread_drop':1.1,'ring_widen':2,'ring_height_drop':4}


def main():
    install()
    work=ROOT/'build/horse-motion-implementation'
    *_,supports,paths=prepare(SimpleNamespace(trace=ROOT/'build/horse-canter-sequence/trace.csv',**FIT))
    (work/'canter/saddle-base.json').write_text(json.dumps([list(v.co) for v in supports.saddle.data.vertices])+'\n')
    (work/'canter/saddle-vertices.json').write_text(json.dumps([list(v.co) for v in supports.key.data])+'\n')
    (work/'stirrup-fit.json').write_text(json.dumps({**supports.description,**FIT},indent=2)+'\n')
    print('STIRRUP GEOMETRY FIT',FIT,flush=True)


if __name__=='__main__':main()
