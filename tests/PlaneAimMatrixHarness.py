"""Check the production inverse-vector wrapper against the IDA call contract."""
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'internal/scene_math.cpp').read_text()
start = source.index('__m128 __vectorcall NiMatrix33::MultiplyVectorInv(')
wrapper = source[start:source.index('\n}', start) + 2]
fixture = r'''
#include <immintrin.h>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cmath>
#define __vectorcall
struct NiVector3 {
 float x=0,y=0,z=0;
 NiVector3()=default;
 explicit NiVector3(__m128 v){float lanes[4];_mm_storeu_ps(lanes,v);x=lanes[0];y=lanes[1];z=lanes[2];}
};
struct NiMatrix33 {
 float cr[3][3]={{0,-1,0},{.8f,0,-.6f},{.6f,0,.8f}};
 __m128 MultiplyVectorInv(__m128 vector)const;
};
const NiMatrix33* expected;
unsigned calls=0;
template<class T> T CdeclCall(std::uintptr_t address,NiVector3* out,NiVector3* input,const NiMatrix33* matrix){
 assert(address==0x4B3AE0&&matrix==expected&&out!=input);
 assert(input->x==0&&input->y==800&&input->z==-530);
 ++calls;
 //ida 0x4b3ae0: cdecl(out, vector, matrix), column dot products, eax = out
 out->x=322;out->y=0;out->z=-904;
 return out;
}
'''
main = r'''
int main(){
 NiMatrix33 matrix;expected=&matrix;
 float lanes[4];_mm_storeu_ps(lanes,matrix.MultiplyVectorInv(_mm_set_ps(123,-530,800,0)));
 assert(calls==1&&lanes[0]==322&&lanes[1]==0&&lanes[2]==-904&&lanes[3]==0);
 puts("PASS native inverse-vector wrapper: cdecl argument order, distinct output, returned SIMD lanes");
}
'''
with tempfile.TemporaryDirectory(prefix='plane-aim-matrix-') as folder:
    path = Path(folder) / 'test.cpp'
    exe = Path(folder) / 'test'
    path.write_text(fixture + wrapper + main)
    subprocess.run(['g++', '-std=c++17', '-O1', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-no-pie', str(path), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
