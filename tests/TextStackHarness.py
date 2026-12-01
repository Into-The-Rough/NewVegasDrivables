"""Text stack: a line of text that would lie over one drawn already moves under it, at every height, and the search for its place always ends."""
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]

CHECKS = r'''
#include <cassert>
#include <cstdio>
#include "drivables/TextStack.h"
using namespace Drivables;
int main(){
 const float row=18,span=900;
 //a line alone stays where it is asked for
 assert(TextStack::Under(100,200,nullptr,0,row,span)==200);
 unsigned moved=0;
 for(int i=0;i<200000;++i){
  //heights whose sum with a row rounds down among them
  const float y=i*.005f+.3f;
  const TextStack::Line drawn[3]={{100,y},{140,y+row},{2000,y+2}};
  const float at=TextStack::Under(120,y+3,drawn,3,row,span);
  for(int k=0;k<2;++k)assert(!(at<drawn[k].y+row&&at>drawn[k].y-row));
  assert(at>=y+3&&at<=y+3*row);
  moved+=at>y+3;
  //a line far to one side is left alone
  assert(TextStack::Under(1200,y+3,drawn,2,row,span)==y+3);}
 assert(moved==200000);
 std::puts("text stack: an overlapping line goes under the lines before it at every height and the search ends");
}
'''

if __name__ == "__main__":
    with TemporaryDirectory() as tmp:
        cpp, exe = Path(tmp) / "test.cpp", Path(tmp) / "test"
        cpp.write_text(CHECKS, encoding="utf-8")
        for flags in [["-O2"], ["-O0", "-mfpmath=sse"]]:
            subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", *flags, "-I", str(ROOT), str(cpp), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True, timeout=120)
