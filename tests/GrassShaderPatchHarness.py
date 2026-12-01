"""Run the production C++ grass patcher, including both grass-bend hook orders."""
from pathlib import Path
import ctypes
import subprocess
root=Path(__file__).resolve().parents[1];work=root/'build/grass_fleet_20260913'
def function(path,name):
 text=path.read_text();start=text.index(name);start=text.rfind('\n',0,start)+1
 body=text.index('{',start);end=body+1;depth=1
 while depth:depth+=(text[end]=='{')-(text[end]=='}');end+=1
 return text[start:end]
cpp='#include <cstdio>\n#include <cstdlib>\n#include <cstring>\n'+function(root/'drivables/GrassShield.cpp','char* PatchDisassembly(')
cpp+='\nnamespace Bend {\n'+function(root.parent/'ThereStandsTheGrassNVSE/features/GrassBend.cpp','char* Patch(')+'\n}\n'
cpp+='extern "C" {char* grass(const char* text,bool* present){return PatchDisassembly(text,*present);} char* bend(const char* text){return Bend::Patch(text);} void release(char* value){free(value);}}\n'
path=work/'grass-patch.cpp';path.write_text(cpp)
subprocess.run(['g++','-std=c++17','-O2','-Wall','-Wextra','-Werror','-shared','-fPIC',str(path),'-o',str(work/'grass-patch.so')],check=True)
lib=ctypes.CDLL(str(work/'grass-patch.so'));lib.grass.argtypes=[ctypes.c_char_p,ctypes.POINTER(ctypes.c_bool)];lib.grass.restype=ctypes.c_void_p
lib.bend.argtypes=[ctypes.c_char_p];lib.bend.restype=ctypes.c_void_p;lib.release.argtypes=[ctypes.c_void_p]
def grass(text,repeat=False,reject=False):
 present=ctypes.c_bool();pointer=lib.grass(text.encode(),ctypes.byref(present))
 if repeat:assert present.value and not pointer;return text
 if reject:assert not present.value and not pointer;return text
 assert pointer and not present.value
 try:return ctypes.string_at(pointer).decode()
 finally:lib.release(pointer)
def bend(text):
 pointer=lib.bend(text.encode());assert pointer
 try:return ctypes.string_at(pointer).decode()
 finally:lib.release(pointer)
count=0
for p in (root.parent/'ThereStandsTheGrassNVSE/shaders/disasm').glob('GRASS*.vso.asm'):
 original=p.read_text();patched=grass(original)
 for label,text in [('vanilla',patched),('bend-first',grass(bend(original))),('grass-first',bend(patched))]:
  out=work/'shader-sources'/label/p.name;out.parent.mkdir(parents=True,exist_ok=True);out.write_text(text)
  grass(text,repeat=True)
 grass(original+'\nmov r8, c0\n',reject=True)
 grass(original+'\nmov r7, c250\n',reject=True)
 count+=1
assert count==48
print('PASS actual C++ patcher: 48 permutations, both grass-bend orders, repeat detection and register-conflict rejection')
