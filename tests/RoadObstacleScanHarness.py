"""Exercise the grid reader against replaceable cells with scoped reference locks."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/RoadObstacles.cpp").read_text()
reader = source[source.index("	constexpr ULONGLONG kShareMs"):]
key = source[source.index("	int64_t Key("):source.index("	void Build(")]
stubs = r'''
#include "drivables/RoadObstacles.h"
#include <chrono>
#include <cmath>
#include <cassert>
#include <cstdio>
using UInt32 = uint32_t;
using ULONGLONG = uint64_t;
static ULONGLONG now = 10;
ULONGLONG GetTickCount64() { return now; }
static unsigned locks, visits;
struct List {
 unsigned id;
 struct Iterator {
  unsigned id;
  explicit operator bool() const { return id != 0; }
  unsigned Get() const { assert(locks == 1); return id; }
  void operator++() { id = 0; }
 };
 Iterator Begin() const { assert(locks == 1); return {id}; }
};
struct TESObjectCELL {
 unsigned refID;
 Drivables::RoadObstacles::Cell* exteriorCoords;
 List objectList;
 bool IsInterior() const { return !exteriorCoords; }
 void RefLockEnter() { assert(!locks); ++locks; ++visits; }
 void RefLockLeave() { assert(locks == 1); --locks; }
};
struct GridCellArray { unsigned gridSize; TESObjectCELL** gridCells; };
struct World { unsigned refID; };
struct TES {
 bool currentInterior;
 GridCellArray* gridCellArray;
 World* currentWrldspc;
 static TES* GetSingleton() { static TES tes{}; return &tes; }
};
namespace Drivables::RoadObstacles {
 bool Read(unsigned id, Lanes::Footprint& print) {
  assert(locks == 1);
  print.ref = id;
  print.x = id % 2 ? 100 : 1500;
  return true;
 }
'''
exercise = r'''
int main()
{
 using namespace Drivables::RoadObstacles;
 Cell coordinates[25];
 TESObjectCELL cells[25], *slots[25];
 for (unsigned i = 0; i < 25; ++i) {
  coordinates[i] = {int(i / 5), int(i % 5)};
  cells[i] = {i + 1, &coordinates[i], {i + 1}};
  slots[i] = &cells[i];
 }
 World world{1};
 GridCellArray grid{5, slots};
 auto* tes = TES::GetSingleton();
 *tes = {false, &grid, &world};
 Index odd, even;
 odd.buckets.insert(Key(100, 0));
 even.buckets.insert(Key(1500, 0));
 std::vector<Lanes::Footprint> found;
 std::vector<Cell> loaded;
 auto step = [&] {
  visits = 0;
  now += 13;
  bool ready = Advance();
  assert(!locks && visits <= 3);
  if (!ready) {
   assert(!Gather(odd, found, loaded));
   assert(found.empty() && loaded.empty());
  }
  return ready;
 };
 auto finish = [&] {
  unsigned frames = 1;
  while (!step()) assert(++frames <= 25);
  assert(Gather(odd, found, loaded));
  assert(loaded.size() == 25 && found.size() == 13);
  return frames;
 };
 assert(finish() >= 9);
 assert(step() && !visits);
 assert(Gather(even, found, loaded) && found.size() == 12);
 for (auto& f : found) assert(f.ref % 2 == 0);
 now += 300;
 assert(!step());
 TESObjectCELL replacement{100, coordinates, {101}};
 slots[0] = &replacement;
 finish();
 assert(found.front().ref == 101);
 ++world.refID;
 replacement.objectList.id = 103;
 assert(!step());
 tes->currentInterior = true;
 assert(!step() && !visits);
 tes->currentInterior = false;
 replacement.objectList.id = 105;
 finish();
 assert(found.front().ref == 105);
 Reset();
 assert(!step());
 Reset();
 assert(!Gather(odd, found, loaded));
 grid.gridCells = nullptr;
 assert(!step());
 std::puts("PASS bounded shared scan, cell replacement, world change, reset and lock lifetime");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / "scan.cpp"
    path.write_text(stubs + key + reader + exercise)
    exe = Path(tmp) / "scan"
    subprocess.run(["g++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(root),
                    str(path), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
