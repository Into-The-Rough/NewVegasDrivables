"""Exercise captured presentation ownership across temporary session switches."""
from pathlib import Path
from tempfile import TemporaryDirectory
import runpy
import subprocess

root = Path(__file__).resolve().parents[1]
shared = runpy.run_path(str(root / 'tests/TeardownOwnershipHarness.py'))
code = shared['fixture'].split('int main(')[0] + r'''
int main(){
 using PlayerPresentation::Owner;
 for(bool player:{false,true})for(bool fade:{false,true})
 for(bool exposed:{false,true})for(bool vehiclePresent:{false,true}){
  Seed(true);
  s_cur=player?&s_playerSession:&s_aiSessions[0];
  const auto owner=s_cur==&s_playerSession?Owner::Player:Owner::Other;
  {
   BankScope callback(player?&s_aiSessions[0]:&s_playerSession);
   s_aiDriving=false;
   PlayerPresentation::EndRadioAndTrim(owner);
   PlayerPresentation::DetachTow(owner);
   PlayerPresentation::StopAudio(owner,fade);
   PlayerPresentation::ReleaseCombat(owner,vehiclePresent?&vehicle:nullptr,
                                      PlayerCharacter::GetSingleton(),exposed);
   PlayerPresentation::ClearCombatQueue(owner);
  }
  assert(s_cur==(player?&s_playerSession:&s_aiSessions[0]));
  assert(s_playerSession.driving && s_aiSessions[0].driving);
  assert(VehicleRadio::nativeOn==!player && trailerEnds==unsigned(player));
  assert(VehicleRadio::s_activeVehicle==(player?0u:100u));
  assert(mixerStops==unsigned(player) && hornStops==mixerStops && impactStops==mixerStops);
  assert(fadeStops==unsigned(player && fade) && hardStops==unsigned(player && !fade));
  assert(selectionClears==unsigned(player));
  assert(s_combatProxyCount==(player?0u:7u) && s_combatProxyDropped==(player?0u:3u));
  assert(s_combatProxyTimer==(player?0:2) && s_combatProxyFirstScan==!player);
  std::string expected;
  if(player){expected="RC";if(vehiclePresent && !exposed)expected+='X';expected+="UTLM";}
  assert(calls==expected);
 }
 for(bool player:{false,true})for(bool fade:{false,true}){
  Seed(true);s_cur=player?&s_playerSession:&s_aiSessions[0];
  const auto owner=player?Owner::Player:Owner::Other;
  s_aiDriving=false;
  StopEngineLoop(owner,fade);
  assert(calls=="E" && !s_engineOn && !s_boostActive && !s_engStartTimer);
  assert(mixerStops==unsigned(player) && hornStops==mixerStops && impactStops==mixerStops);
  assert(fadeStops==unsigned(player && fade) && hardStops==unsigned(player && !fade));
  assert(selectionClears==unsigned(player));
  assert(VehicleRadio::nativeOn && !trailerEnds && s_combatProxyCount==7);
 }
 for(bool player:{false,true})for(bool aiScope:{false,true})for(bool exposed:{false,true})
 for(bool defer:{false,true})for(auto reason:{VehicleCamera::kNormalExit,
       VehicleCamera::kDeath,VehicleCamera::kWorldReset})for(unsigned saved=0;saved<256;++saved){
  Seed(true);s_cur=aiScope?&s_aiSessions[0]:&s_playerSession;
  auto previous=s_cur;
  const auto owner=player?Owner::Player:Owner::Other;
  auto pc=PlayerCharacter::GetSingleton();pc->pcControlFlags=0xEF;
  s_savedControlFlags=static_cast<UInt8>(saved);
  s_playerSession.cfg.exposed=exposed;s_aiSessions[0].cfg.exposed=!exposed;
  s_playerSession.uncullFrames=9;s_aiSessions[0].uncullFrames=11;
  const bool held=saved&1;s_cameraTransition.controlsHeld=held;
  PlayerPresentation::RestoreRider(owner,pc,reason,defer);
  assert(s_cur==previous && s_aiSessions[0].uncullFrames==11);
  assert(s_aiSessions[0].riderCameraOffset.x==1);
  unsigned expected=0xEF;
  //an exposed ride holds sneak only, and gives it back on a deferred handoff no camera transition holds
  if(player && (!defer || (exposed && !held))){
   const unsigned mask=exposed?0x40u:kDrivingControlMask;
   for(unsigned bit=1;bit<=128;bit*=2)
    if((mask&bit) && !(saved&bit))expected&=~bit;
  }
  assert(pc->pcControlFlags==expected);
  if(player){
   assert(riderCalls=="ILUCHBGEVXDR");
   assert(calls=="P" && cameraReason==reason && crosshair==!defer && culled==defer);
   assert(s_playerSession.uncullFrames==(defer?0u:5u));
   assert(s_playerSession.riderCameraOffset.x==0 && s_playerSession.riderCameraOffset.y==0
          && s_playerSession.riderCameraOffset.z==0);
   assert(controllerPhase==(reason==VehicleCamera::kDeath?"death":
                           reason==VehicleCamera::kWorldReset?"world-reset":"exit"));
  }else{
   assert(riderCalls.empty() && calls.empty() && s_playerSession.uncullFrames==9);
   assert(s_playerSession.riderCameraOffset.x==1);
   PlayerPresentation::RestoreRider(owner,nullptr,reason,defer);
  }
 }
 for(bool player:{false,true})for(unsigned phase:{0u,1u,2u,7u})for(bool active:{false,true}){
  Seed(true);s_cur=player?&s_aiSessions[0]:&s_playerSession;
  auto previous=s_cur;const auto owner=player?Owner::Player:Owner::Other;
  s_cameraTransition.active=active;
  PlayerPresentation::CancelTransition(owner,phase);
  assert(s_cameraTransition.active==(active && (!player || phase==2)));
  PlayerPresentation::ResetWeapons(owner);
  assert(weaponResets==unsigned(player) && s_cur==previous);
  s_camLookIn=s_camLookApplied=s_camRoll=3;
  s_dirActive=true;s_dirWeight=s_dirRollTimer=s_dirCalmTimer=4;
  PlayerPresentation::FinishVehicleExit(owner);
  assert(s_cur==previous && calls==(player?"WHD":""));
  assert(s_camLookIn==(player?0:3) && s_camLookApplied==s_camLookIn && s_camRoll==s_camLookIn);
  assert(s_dirActive==!player && s_dirWeight==(player?0:4));
  assert(s_dirRollTimer==s_dirWeight && s_dirCalmTimer==s_dirWeight);
 }
 std::puts("player presentation: ownership, scoped banks, control flags, handoff reasons, camera/HUD ordering and audio passed");
}
'''
if 's_playerSession.riderSeat.cameraOffset' in shared['core']:
    code = code.replace('.riderCameraOffset', '.riderSeat.cameraOffset')
with TemporaryDirectory(prefix='player-presentation-') as directory:
    path = Path(directory)
    cpp = path / 'test.cpp'
    cpp.write_text(code)
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g',
                        '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root / 'drivables'), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
