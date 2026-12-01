"""Assemble shader sources emitted by the production C++ patch harness (Windows Python)."""
import argparse
from pathlib import Path
from validate_highwayman_grass_shader import D3DX

def main():
    parser=argparse.ArgumentParser();parser.add_argument('directory',type=Path);args=parser.parse_args()
    compiler=D3DX()
    for label in ['vanilla','bend-first','grass-first']:
        files=list((args.directory/label).glob('*.asm'));assert len(files)==48
        for path in files:
            bytecode=compiler.assemble(path.read_text())
            text=compiler.disassemble(bytecode)
            assert 'def c250, -32768' in text and 'sge r8.w, r8.w, c250.x' in text
        print(label,'48/48 assembled',flush=True)

if __name__=='__main__':main()
