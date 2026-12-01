"""AI bike and motorbike riders come off on a crash, a rollover or a hard hit, and are watched to remount."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def squash(text):
	return re.sub(r'\s+', '', text)


main = squash((ROOT / 'Drivables.cpp').read_text(encoding='utf-8'))
throw = squash((ROOT / 'drivables/AiRiderThrow.cpp').read_text(encoding='utf-8'))
project = (ROOT / 'DrivablesNVSE.vcxproj').read_text(encoding='utf-8')

assert 'returnHasExposedRider(config)&&!config.hoverBike&&!config.livingMount;' in main, \
	'every exposed ride throws its rider, a hover bike absorbs the hit and a horse has its own falls'
assert 'if(s_aiDriving){if(strength>=0.25f&&DrivingDynamics::Finite(strength)&&AiThrowsRider(s_cfg))s_impactBailoutPending=true;returntrue;}' in main, \
	'an ai bike takes the same impact threshold as the player'
assert 'if(s_aiDriving){if(s_impactBailoutPending)QueueAiRiderThrow(veh);s_impactBailoutPending=s_balanceBailoutPending=false;}' in main, \
	'an ai pending bailout becomes a queued throw instead of being dropped'
assert 'if(!veh||!AiThrowsRider(s_cfg))return;AiRiderThrow::Queue(s_vehRefID,s_aiNpc.RefID(),' in main, 'only an exposed bike rider is queued'
assert 'if(s_aiDriving)s_impactBailoutPending=s_balanceBailoutPending=false;' not in main, 'no ai bailout is silently cleared'
loop = main.index('for(UInt32ai=0;ai<kMaxAiSessions;ai++){if(!s_aiSessions[ai].driving)continue;BankScopescope(&s_aiSessions[ai]);UpdateDriving(dt);')
flush = main.index('AiRiderThrow::Flush();')
player = main.index('performance.Next(HordePerformance::UpdatePhase::PlayerDriving);')
assert loop < flush < player, 'throws run after every ai bank and before the player pass, outside any bank scope'
assert main.count('AiRiderThrow::Flush();') == 1
capture = throw.index('boolfall=riding&&BicycleFall::Capture(riding,riding->GetRefNiNode(),hull,pose);')
stop = throw.index('if(!StopRideByVehicle(t.vehicle,false))continue;')
restore = throw.index('if(fall)fall=BicycleFall::Restore(rider,pose);')
push = throw.index('rider->baseProcess->PushActorAway(rider,origin.x,origin.y,origin.z,force);')
inherit = throw.index('unsignedinherited=fall?BicycleFall::InheritMotion(rider,pose):0;')
park = throw.index('RiderBrain::NoteUnseated(t.rider,t.vehicle);')
assert capture < stop < restore < push < inherit < park, \
	'the riding pose and bike motion are read first, the ride ends, the rider ragdolls from that pose with the bike\'s motion, then is watched to remount'
assert 'if(force>0)rider->baseProcess->PushActorAway' not in throw, 'every fall ragdolls, as the player\'s does'
assert 'rider->GetDead()||rider->GetIsGhost()||!rider->baseProcess||!rider->GetRefNiNode()' in throw, 'only a live loaded rider is pushed'
assert 'drivables\\AiRiderThrow.cpp' in project
assert 'floatforce=speed>=kThrowSpeed?rider->AdjustPushForce(VehicleBailout::PushForce(speed)):0;' in throw, 'a toppling bike at a walk drops its rider'
brain = squash((ROOT / 'drivables/RiderBrain.cpp').read_text(encoding='utf-8'))
traffic = squash((ROOT / 'drivables/Traffic.cpp').read_text(encoding='utf-8'))
assert traffic.count('RiderBrain::NoteUnseated(car.driverID,car.vehID);') == 2, 'a rider forced off to fight or bailing out remounts once it is out of the fight'
assert 'if(unseated?npc->baseProcess&&npc->baseProcess->GetKnockedState():!WantsToRide(npc,veh))returnfalse;' in brain, 'a thrown rider remounts once up, whatever its package'
assert 'if(s_aiDriving&&IsUnoccupiedCoasting(veh->refID)){' in main and 'boolresumeMovingCoast=!s_aiDriving&&profile' in main, 'an ai mount never takes over a coast, its resume moves the player'
print('ai rider throw: bikes and motorbikes, impact and rollover, flush order, remount watch pass')
