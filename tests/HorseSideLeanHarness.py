"""Exercise mounted side lean through the production ground adapter."""
import ast
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
tree = ast.parse((ROOT / 'tests/HorseSlopeSceneHarness.py').read_text())
fixture = next(ast.literal_eval(n.value) for n in tree.body if isinstance(n, ast.Assign)
               and any(isinstance(t, ast.Name) and t.id == 'fixture' for t in n.targets))
source = (ROOT / 'drivables/HorseMount.cpp').read_text()
header = (ROOT / 'drivables/HorseMount.h').read_text()

def block(name, text=source):
    start = text.index(name)
    end = text.index('{', start) + 1
    depth = 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]

fixture = fixture.replace('@declarations@', '\n'.join((block('enum Action :') + ';',
    block('enum SoloClip :', header) + ';', block('struct Signals', header) + ';')))
assert ' float slopeRoll=0,' in fixture and ' bool active=true,suspended=false,' in fixture
assert 'struct {unsigned livingMountSolo=255;} mountSolo;struct {float speed=' in fixture and '} planarMotion;' in fixture
fixture = fixture.replace('float grade=0.2f;', 'float grade=0.2f,sideGrade=0;')
fixture = fixture.replace('*normal={-std::sin(grade)*std::sin(horse.rotation.z),-std::sin(grade)*std::cos(horse.rotation.z),std::cos(grade)};', '''
  float gx=std::tan(grade)*std::sin(horse.rotation.z)+sideGrade*std::cos(horse.rotation.z);
  float gy=std::tan(grade)*std::cos(horse.rotation.z)-sideGrade*std::sin(horse.rotation.z);
  float length=std::sqrt(gx*gx+gy*gy+1);*normal={-gx/length,-gy/length,1/length};''')
production = '\n'.join(block(name) for name in ('static NiAVObject* SlopeNode(',
    'static void ForgetHorseSlope(', 'static void ResetHorseSlope(', 'static void BindHorseSlope(',
    'static HorseSlope::Reason SlopeContextReason(', 'static HorseSlope::Solution SampleHorseGround(',
    'static void TraceSlope(', 'static void UpdateSlope('))
tests = r'''
int main(){
 for(float yaw:{0.f,.7f,1.57f,3.14f,5.f})for(float forward:{-.6f,0.f,.6f})
 for(float side:{-1.f,-.1f,0.f,.1f,1.f})for(float fps:{30.f,60.f,144.f}){
  NiNode root;horse.root=&root;horse.rotation.z=yaw;Rider r;
  grade=forward;sideGrade=side;Drivables::bank.planarMotion.speed=0;
  auto signals=GroundedSignals();
  for(unsigned i=0;i<unsigned(fps*3);++i)UpdateSlope(r,signals,1/fps);
  assert(std::fabs(r.slope.pitch-forward)<.00001f);
  assert(std::fabs(r.slopeRoll)<=HorseSlope::kMaxRoll+.000001f);
  assert(std::fabs(r.slopeRoll-HorseSlope::SideRoll(side,forward))<.00001f);
  Drivables::bank.planarMotion.speed=120;
  for(unsigned i=0;i<unsigned(fps*3);++i)UpdateSlope(r,signals,1/fps);
  assert(std::fabs(r.slopeRoll-HorseSlope::SideRoll(side,forward))<.00001f);
  assert(std::fabs(r.slope.pitch-forward)<.00001f);
  if(side==0 && forward==0){
   for(float sign:{-1.f,1.f}){
    signals.yawRate=sign*45;Drivables::bank.planarMotion.speed=400;
    for(unsigned i=0;i<unsigned(fps*3);++i)UpdateSlope(r,signals,1/fps);
    assert(-sign*r.slopeRoll>.19f && std::fabs(r.slopeRoll)<=HorseSlope::kTurnBankLimit+.00001f);
   }
   signals.yawRate=0;
  }
  Drivables::bank.planarMotion.speed=0;Drivables::s_mountPhase=true;
  for(unsigned i=0;i<unsigned(fps*3);++i)UpdateSlope(r,signals,1/fps);
  assert(std::fabs(r.slopeRoll)<=HorseSlope::kMaxRoll+.000001f);
  Drivables::s_mountPhase=false;signals.airborne=true;signals.grounded=false;
  for(unsigned i=0;i<unsigned(fps*3);++i)UpdateSlope(r,signals,1/fps);
  assert(r.slopeRoll==0&&r.slope.pitch==0);
 }
 assert(HorseSlope::SideRoll(NAN,0)==0&&HorseSlope::SideRoll(0,NAN)==0);
 puts("mounted side lean: five headings, three forward grades, five cross slopes, three frame rates, ride/mount/air transitions passed");
}
'''
with TemporaryDirectory() as directory:
    cpp = Path(directory) / 'test.cpp'
    binary = Path(directory) / 'test'
    cpp.write_text(fixture + production + tests)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                    '-I', str(ROOT), str(cpp), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
