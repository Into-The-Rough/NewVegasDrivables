import argparse
import json
import math
from collections import Counter
from io import BytesIO
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat

from build_skeleton_collision import (LAYER_BIPED, UNITS_PER_HAVOK,
	blend_object, set_body_fields)


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_SOURCE_ROOT = ROOT / "assets/work/hap-horse-spike"
SHAPE_NAMES = {
	b"Horse Body",
	b"Horse Eyes",
	b"Horse Mane1",
	b"Horse Tail",
	b"Saddle",
	b"Reins Head",
	b"Tether Lead",
}
ANIMATIONS = (
	("HAP_Horse_Idle.kf", "mtidle.kf", b"Idle", 20, None, True),
	("HAP_Horse_Walk_IP.kf", "locomotion/mtforward.kf", b"Forward", 30,
		"walk", True),
	("HAP_Horse_Walk_Back_IP.kf", "locomotion/mtbackward.kf", b"Backward", 30,
		"backward", True),
	("HAP_Horse_Walk_Left_IP.kf", "locomotion/mtleft.kf", b"Left", 30,
		None, True),
	("HAP_Horse_Walk_Right_IP.kf", "locomotion/mtright.kf", b"Right", 30,
		None, True),
	("HAP_Horse_Trot_IP.kf", "locomotion/mtfastforward.kf", b"FastForward", 30,
		"trot", True),
	("HAP_Horse_Trot_Left_IP.kf", "locomotion/mtfastleft.kf", b"FastLeft", 30,
		None, True),
	("HAP_Horse_Trot_Right_IP.kf", "locomotion/mtfastright.kf", b"FastRight", 30,
		None, True),
	("HAP_Horse_Sprint_IP.kf", "locomotion/mtfastbackward.kf", b"FastBackward", 30,
		None, True),
	("HAP_Horse_Sprint_Left_IP.kf", "locomotion/mtdodgeleft.kf", b"DodgeLeft", 30,
		None, True),
	("HAP_Horse_Sprint_Right_IP.kf", "locomotion/mtdodgeright.kf", b"DodgeRight", 30,
		None, True),
	("HAP_Horse_Jump_Forward.kf", "mtjumpstart.kf", b"JumpStart", 40,
		None, False),
	("HAP_Horse_Neigh.kf", "actions/neigh.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Idle_Head_Shake.kf", "tether/head_shake.kf", b"SpecialIdle",
		60, None, False),
	("HAP_Horse_Idle_Look.kf", "tether/look.kf", b"SpecialIdle",
		60, None, False),
	("HAP_Horse_Idle_Look_Opp.kf", "tether/look_opp.kf", b"SpecialIdle",
		60, None, False),
	("HAP_Horse_Idle_Step.kf", "tether/step.kf", b"SpecialIdle",
		60, None, False),
	("HAP_Horse_Jump_Canter.kf", "actions/jump_canter.kf", b"SpecialIdle", 60,
		None, False),
	("HAP_Horse_Canter_IP.kf", "locomotion/mtdodgeforward.kf", b"DodgeForward", 30,
		None, True),
	("HAP_Horse_Canter_Left_IP.kf", "locomotion/mtjumploopleft.kf", b"JumpLoopLeft",
		30, None, True),
	("HAP_Horse_Canter_Right_IP.kf", "locomotion/mtjumploopright.kf",
		b"JumpLoopRight", 30, None, True),
	("HAP_Horse_Idle.kf", "mtturnleft.kf", b"TurnLeft", 30, None, True),
	("HAP_Horse_Idle.kf", "mtturnright.kf", b"TurnRight", 30, None, True),
	("HAP_Horse_Turn_Left_IP.kf", "actions/turn_left.kf", b"SpecialIdle", 60,
		None, True),
	("HAP_Horse_Turn_Right_IP.kf", "actions/turn_right.kf", b"SpecialIdle", 60,
		None, True),
	("HAP_Horse_Death01.kf", "death.kf", b"Death", 71, None, False),
	("HAP_Horse_Death01.kf", "mtdeath.kf", b"Death", 71, None, False),
	("HAP_Horse_Death01.kf", "h2hdeath.kf", b"Death", 71, None, False),
	("HAP_Horse_Death01.kf", "actions/death01.kf", b"SpecialIdle", 90, None, False),
	("HAP_Horse_Death01_Opp.kf", "actions/death01_opp.kf", b"SpecialIdle", 90, None, False),
	("HAP_Horse_Death02.kf", "actions/death02.kf", b"SpecialIdle", 90, None, False),
	("HAP_Horse_Death02_Opp.kf", "actions/death02_opp.kf", b"SpecialIdle", 90, None, False),
	("HAP_Horse_Death_Gallop.kf", "actions/death_gallop.kf", b"SpecialIdle", 90, None, False),
	("HAP_Horse_Get_Hit_Front_Left.kf", "recoil.kf", b"Recoil", 55, None, False),
	("HAP_Horse_Get_Hit_Front_Left.kf", "h2hrecoil.kf", b"Recoil", 55, None, False),
	("HAP_Horse_Get_Hit_Front_Left.kf", "actions/hit_front_left.kf", b"SpecialIdle", 90, None, False),
	("HAP_Horse_Get_Hit_Front_Right.kf", "actions/hit_front_right.kf", b"SpecialIdle", 90, None, False),
	("HAP_Horse_Get_Hit_Left.kf", "actions/hit_left.kf", b"SpecialIdle", 90, None, False),
	("HAP_Horse_Get_Hit_Right.kf", "actions/hit_right.kf", b"SpecialIdle", 90, None, False),
	("HAP_Horse_Get_Hit_Back_Left.kf", "actions/hit_back_left.kf", b"SpecialIdle", 90, None, False),
	("HAP_Horse_Get_Hit_Back_Right.kf", "actions/hit_back_right.kf", b"SpecialIdle", 90, None, False),
	#extra clips from build_hap_horse.EXTRA_CLIPS. gallop rides the free movement
	#groups, jump loop and land carry the fall clips, actions and tether idles are
	#special idles the plugin plays by form, library clips wait for a mechanism
	("HAP_Horse_Gallop_IP.kf", "locomotion/mtjumploopforward.kf", b"JumpLoopForward", 30, None, True),
	("HAP_Horse_Gallop_Left_IP.kf", "locomotion/mtjumploopbackward.kf", b"JumpLoopBackward", 30, None, True),
	("HAP_Horse_Gallop_Right_IP.kf", "locomotion/mtdodgeback.kf", b"DodgeBack", 30, None, True),
	("HAP_Horse_Amble_IP.kf", "library/amble.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Trot_Pace_IP.kf", "library/trot_pace.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Walk_Left_135.kf", "actions/walk_left_135.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Walk_Right_135.kf", "actions/walk_right_135.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Walk_Left_180.kf", "actions/walk_left_180.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Walk_Right_180.kf", "actions/walk_right_180.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Trot_Left_135.kf", "actions/trot_left_135.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Trot_Right_135.kf", "actions/trot_right_135.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Canter_Left_135.kf", "actions/canter_left_135.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Canter_Right_135.kf", "actions/canter_right_135.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Turn_Left_Strafe.kf", "actions/turn_left_strafe.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Turn_Right_Strafe.kf", "actions/turn_right_strafe.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Turn_Neigh_Left.kf", "actions/turn_neigh_left.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Turn_Neigh_Right.kf", "actions/turn_neigh_right.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Walk_Start.kf", "actions/walk_start.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Walk_End_Left.kf", "actions/walk_end_left.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Walk_End_Right.kf", "actions/walk_end_right.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Walk_Up_IP.kf", "library/walk_up.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Walk_Down_IP.kf", "library/walk_down.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Idle_Incline_Decline.kf", "library/idle_incline_decline.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Walk_Strafe_Left_IP.kf", "library/walk_strafe_left.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Walk_Strafe_Right_IP.kf", "library/walk_strafe_right.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Walk_Strafe_Forward_Left_IP.kf", "library/walk_strafe_forward_left.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Walk_Strafe_Forward_Right_IP.kf", "library/walk_strafe_forward_right.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Trot_Strafe_Left_IP.kf", "library/trot_strafe_left.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Trot_Strafe_Right_IP.kf", "library/trot_strafe_right.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Trot_Strafe_Forward_Left_IP.kf", "library/trot_strafe_forward_left.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Trot_Strafe_Forward_Right_IP.kf", "library/trot_strafe_forward_right.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Canter_Strafe_Left_IP.kf", "library/canter_strafe_left.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Canter_Strafe_Right_IP.kf", "library/canter_strafe_right.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Canter_Strafe_Forward_Left_IP.kf", "library/canter_strafe_forward_left.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Canter_Strafe_Forward_Right_IP.kf", "library/canter_strafe_forward_right.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Walk_Back_Left_IP.kf", "library/walk_back_left.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Walk_Back_Right_IP.kf", "library/walk_back_right.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Jump_Gallop.kf", "actions/jump_gallop.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Jump_Sprint.kf", "actions/jump_sprint.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Jump_Canter_Land.kf", "actions/jump_canter_land.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Fall_From_Edge.kf", "library/fall_from_edge.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Fall_Low.kf", "library/fall_low.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Fall_High.kf", "mtjumploop.kf", b"JumpLoop", 40, None, True),
	("HAP_Horse_Fall_Low_Forward.kf", "library/fall_low_forward.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Fall_High_Forward.kf", "library/fall_high_forward.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Fall_Land.kf", "mtjumpland.kf", b"JumpLand", 40, None, False),
	("HAP_Horse_Fall_Enter_Water.kf", "library/fall_enter_water.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Swim_Idle.kf", "library/swim_idle.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Swim_Forward_IP.kf", "library/swim_forward.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Swim_Back_IP.kf", "library/swim_back.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Swim_Left_IP.kf", "library/swim_left.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Swim_Right_IP.kf", "library/swim_right.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Swim_Back_Left_IP.kf", "library/swim_back_left.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Swim_Back_Right_IP.kf", "library/swim_back_right.kf", b"SpecialIdle", 60, None, True),
	("HAP_Horse_Swim_Turn_Left_90.kf", "library/swim_turn_left_90.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Swim_Turn_Right_90.kf", "library/swim_turn_right_90.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Sleep.kf", "tether/sleep.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Eat.kf", "tether/eat.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Drink.kf", "tether/drink.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Idle_Hop.kf", "tether/idle_hop.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Attack_Front_Legs.kf", "actions/attack_front_legs.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Attack_Back_Leg.kf", "actions/attack_back_leg.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Attack_Back_Legs.kf", "actions/attack_back_legs.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Attack_Back_Leg_Right.kf", "actions/attack_back_leg_right.kf", b"SpecialIdle", 60, None, False),
	("HAP_Horse_Attack_Back_Leg.kf", "attackleft.kf", b"AttackLeft", 60, None, False),
	("HAP_Horse_Attack_Back_Legs.kf", "attackright.kf", b"AttackRight", 60, None, False),
	("HAP_Horse_Attack_Front_Legs.kf", "attackpower.kf", b"AttackPower", 60, None, False),
)
#stance entry frames measured on the exported hoof mesh at 30 hz
FAST_HOOF_FRAMES = {
	"locomotion/mtdodgeforward.kf": (5, 16, 18),
	"locomotion/mtjumploopleft.kf": (5, 16, 18),
	"locomotion/mtjumploopright.kf": (5, 16, 18),
	"locomotion/mtfastbackward.kf": (0, 2, 8, 11),
	"locomotion/mtdodgeleft.kf": (0, 2, 8, 11),
	"locomotion/mtdodgeright.kf": (0, 2, 8, 11),
	"locomotion/mtjumploopforward.kf": (0, 4, 11, 15),
	"locomotion/mtjumploopbackward.kf": (0, 4, 11, 15),
	"locomotion/mtdodgeback.kf": (0, 4, 11, 15),
}
ANIMATION_TEXT_KEYS = {name: () for name in FAST_HOOF_FRAMES}
ANIMATION_TEXT_KEYS.update({
	#left and right need the chain note before the engine accepts end
	"attackleft.kf": ((0.466667, b"hit"), (30 / 30, b"a:R")),
	"attackright.kf": ((0.533333, b"hit"), (35 / 30, b"a:L")),
	"attackpower.kf": ((1.1, b"hit"),),
	"mtidle.kf": ((0.5, b"Enum: Idle"),),
	"locomotion/mtforward.kf": (
		(0.2, b"Sound: DrvHorseFootstep"),
		(0.5, b"Sound: DrvHorseFootstep"),
		(0.766667, b"Sound: DrvHorseFootstep"),
		(1.0, b"Sound: DrvHorseFootstep"),
	),
	"locomotion/mtbackward.kf": (
		(0.366667, b"Sound: DrvHorseFootstep"),
		(0.933333, b"Sound: DrvHorseFootstep"),
	),
	"locomotion/mtleft.kf": (
		(0.3, b"Sound: DrvHorseFootstep"),
		(0.5, b"Sound: DrvHorseFootstep"),
		(0.866667, b"Sound: DrvHorseFootstep"),
		(1.0, b"Sound: DrvHorseFootstep"),
	),
	"locomotion/mtright.kf": (
		(0.266667, b"Sound: DrvHorseFootstep"),
		(0.5, b"Sound: DrvHorseFootstep"),
		(0.833333, b"Sound: DrvHorseFootstep"),
		(1.0, b"Sound: DrvHorseFootstep"),
	),
	"locomotion/mtfastforward.kf": (
		(0.00001, b"Sound: DrvHorseFootstep"),
		(0.4, b"Sound: DrvHorseFootstep"),
	),
	"locomotion/mtfastleft.kf": (
		(0.00001, b"Sound: DrvHorseFootstep"),
		(0.4, b"Sound: DrvHorseFootstep"),
	),
	"locomotion/mtfastright.kf": (
		(0.00001, b"Sound: DrvHorseFootstep"),
		(0.4, b"Sound: DrvHorseFootstep"),
	),
	"actions/turn_left.kf": (
		(0.066667, b"Sound: DrvHorseFootstep"),
		(0.466667, b"Sound: DrvHorseFootstep"),
		(0.666667, b"Sound: DrvHorseFootstep"),
	),
	"actions/turn_right.kf": (
		(0.166667, b"Sound: DrvHorseFootstep"),
		(0.5, b"Sound: DrvHorseFootstep"),
		(0.633333, b"Sound: DrvHorseFootstep"),
	),
	"actions/neigh.kf": ((1.433333, b"Sound: DrvHorseFootstep"),),
	"tether/step.kf": (
		(0.8, b"Sound: DrvHorseFootstep"),
		(1.766667, b"Sound: DrvHorseFootstep"),
		(3.0, b"Sound: DrvHorseFootstep"),
	),
	"death.kf": (
		(0.85, b"Sound: DrvHorseFootstep"),
	),
	"mtdeath.kf": (
		(0.85, b"Sound: DrvHorseFootstep"),
	),
	"h2hdeath.kf": (
		(0.85, b"Sound: DrvHorseFootstep"),
	),
})
ANIMATED_BONES = (
	b"CG", b"Pelvis", b"Spine", b"Spine1", b"Spine2", b"Neck", b"Neck1",
	b"Neck2", b"Head", b"Ear L", b"Ear R", b"Jaw",
	b"L Clavicle", b"L UpperArm", b"L Forearm", b"L Hand", b"L Finger0",
	b"R Clavicle", b"R UpperArm", b"R Forearm", b"R Hand", b"R Finger0",
	b"L Thigh", b"L Calf", b"L HorseLink", b"L Foot", b"L Toe0",
	b"R Thigh", b"R Calf", b"R HorseLink", b"R Foot", b"R Toe0",
	b"Tail01", b"Tail02", b"Tail03", b"Tail04", b"Tail05",
)
CREATURE_BONE_NAMES = {
	name: b"Bip01 Spine0" if name == b"CG" else b"Bip01 " + name
	for name in ANIMATED_BONES
}
FLOAT_MAX = 3.4028234663852886e38
ROOT_HOLD_SECONDS = 0.00001
EXPECTED_WALK_DISTANCE = 98.0
EXPECTED_BACKWARD_DISTANCE = -98.0
EXPECTED_TROT_DISTANCE = 173.4148
CONTROLLER_BOUND_CENTER = (0.0, 12.381170, 67.163483)
CONTROLLER_BOUND_HALF_EXTENTS = (20.254288, 60.925333, 67.163483)
BODY_PART_MIN_WEIGHT = 0.5
BODY_PART_BONES = {
	1: (b"Bip01 Neck", b"Bip01 Neck1", b"Bip01 Neck2", b"Bip01 Head",
		b"Bip01 Jaw", b"Bip01 Ear L", b"Bip01 Ear R"),
	3: (b"Bip01 L UpperArm", b"Bip01 L Forearm", b"Bip01 L Hand",
		b"Bip01 L Finger0"),
	7: (b"Bip01 L Thigh", b"Bip01 L Calf", b"Bip01 L HorseLink",
		b"Bip01 L Foot", b"Bip01 L Toe0"),
	5: (b"Bip01 R UpperArm", b"Bip01 R Forearm", b"Bip01 R Hand",
		b"Bip01 R Finger0"),
	10: (b"Bip01 R Thigh", b"Bip01 R Calf", b"Bip01 R HorseLink",
		b"Bip01 R Foot", b"Bip01 R Toe0"),
}
EXPECTED_BODY_PART_TRIANGLES = {
	b"Horse Body": {0: 1460, 1: 5122, 3: 446, 5: 446, 7: 644, 10: 642},
	b"Horse Eyes": {1: 544},
	b"Horse Mane1": {0: 341, 1: 2019},
	b"Horse Tail": {0: 2119},
	b"Saddle": {0: 8774},
	b"Reins Head": {1: 1918},
	b"Tether Lead": {0: 120},
}
COLLISION_CAPSULES = (
	(b"Bip01 Spine0", (0.0, -0.849331, -4.114721),
		(0.0, -0.722644, -2.583084), 3.052244, 80.0, 2),
	(b"Bip01 Spine1", (1.317981, 0.0, 0.835360),
		(0.608514, 0.0, 2.084948), 3.534899, 50.0, 3),
	(b"Bip01 Spine2", (-0.702202, 0.0, 2.272329),
		(1.455985, 0.0, 2.297088), 3.079244, 50.0, 4),
	(b"Bip01 Neck", (0.715891, 0.0, 1.113611),
		(-1.296718, 0.0, 4.251627), 2.746754, 20.0, 0),
	(b"Bip01 Head", (0.841742, -0.000002, 0.155382),
		(3.948049, -0.000008, -0.218853), 1.787920, 30.0, 1),
	(b"Bip01 Jaw", (-0.000673, -0.000023, 2.082627),
		(0.374511, -0.000003, 0.173267), 1.348044, 5.0, 0),
	(b"Bip01 Ear L", (-0.087136, 0.026117, 1.259989),
		(-0.069211, -0.015224, 0.409358), 0.518565, 3.0, 0),
	(b"Bip01 Ear R", (-0.082672, -0.026048, 1.259800),
		(-0.069256, 0.015308, 0.409619), 0.518639, 3.0, 0),
	(b"Bip01 L UpperArm", (0.141641, 0.043708, 0.527286),
		(0.263072, 0.047231, 3.206731), 1.293043, 20.0, 5),
	(b"Bip01 R UpperArm", (0.141702, -0.044071, 0.529200),
		(0.263835, -0.046797, 3.206411), 1.293312, 20.0, 11),
	(b"Bip01 L Forearm", (-0.178713, 0.071580, 2.641384),
		(-0.058004, 0.118110, 0.248948), 0.722662, 10.0, 6),
	(b"Bip01 R Forearm", (-0.178843, -0.068821, 2.641475),
		(-0.057845, -0.117703, 0.247858), 0.722538, 10.0, 12),
	(b"Bip01 L Hand", (-0.110867, -0.051794, 1.964511),
		(-0.103338, 0.026434, 0.665650), 0.852727, 10.0, 7),
	(b"Bip01 R Hand", (-0.110409, 0.051832, 1.963129),
		(-0.103377, -0.026495, 0.666007), 0.852971, 10.0, 13),
	(b"Bip01 L Thigh", (-0.309959, 0.064421, 1.783454),
		(-0.086306, -0.053731, 2.910308), 2.519797, 30.0, 8),
	(b"Bip01 R Thigh", (-0.315564, -0.048285, 1.795012),
		(-0.091193, 0.058155, 2.901469), 2.523996, 30.0, 14),
	(b"Bip01 L Calf", (-0.242107, -0.036786, 0.056542),
		(-0.106230, -0.054686, 1.641252), 1.233379, 10.0, 9),
	(b"Bip01 R Calf", (-0.240488, 0.037205, 0.060999),
		(-0.106562, 0.054806, 1.640326), 1.234217, 10.0, 15),
	(b"Bip01 L Foot", (-3.085013, -0.001255, -0.651946),
		(2.053958, -0.095646, -0.073384), 0.933615, 10.0, 10),
	(b"Bip01 R Foot", (-3.084836, 0.001363, -0.651749),
		(2.051903, 0.094031, -0.074022), 0.933768, 10.0, 16),
	(b"Bip01 Tail01", (-0.112792, -0.046047, 1.300237),
		(-0.035887, 0.060315, 0.326898), 0.581623, 3.0, 17),
	(b"Bip01 Tail02", (-2.926233, -0.394075, 9.661757),
		(0.746184, -0.385971, 0.585713), 1.417621, 2.0, 17),
)
COLLISION_JOINTS = (
	(b"Bip01 Spine1", b"Bip01 Spine0", "ragdoll"),
	(b"Bip01 Spine2", b"Bip01 Spine1", "ragdoll"),
	(b"Bip01 Neck", b"Bip01 Spine2", "ragdoll"),
	(b"Bip01 Head", b"Bip01 Neck", "ragdoll"),
	(b"Bip01 Jaw", b"Bip01 Head", "ragdoll"),
	(b"Bip01 Ear L", b"Bip01 Head", "ragdoll"),
	(b"Bip01 Ear R", b"Bip01 Head", "ragdoll"),
	(b"Bip01 L UpperArm", b"Bip01 Spine2", "ragdoll"),
	(b"Bip01 L Forearm", b"Bip01 L UpperArm", "hinge"),
	(b"Bip01 L Hand", b"Bip01 L Forearm", "hinge"),
	(b"Bip01 R UpperArm", b"Bip01 Spine2", "ragdoll"),
	(b"Bip01 R Forearm", b"Bip01 R UpperArm", "hinge"),
	(b"Bip01 R Hand", b"Bip01 R Forearm", "hinge"),
	(b"Bip01 L Thigh", b"Bip01 Spine0", "ragdoll"),
	(b"Bip01 L Calf", b"Bip01 L Thigh", "hinge"),
	(b"Bip01 L Foot", b"Bip01 L Calf", "hinge"),
	(b"Bip01 R Thigh", b"Bip01 Spine0", "ragdoll"),
	(b"Bip01 R Calf", b"Bip01 R Thigh", "hinge"),
	(b"Bip01 R Foot", b"Bip01 R Calf", "hinge"),
	(b"Bip01 Tail01", b"Bip01 Spine0", "ragdoll"),
	(b"Bip01 Tail02", b"Bip01 Tail01", "ragdoll"),
)
COLLISION_VERTEX_GROUPS = (
	(b"Bip01 Spine0", b"CG", (b"Pelvis", b"Spine"), 164),
	(b"Bip01 Spine1", b"Spine1", (b"Spine1",), 241),
	(b"Bip01 Spine2", b"Spine2", (b"Spine2", b"L Clavicle", b"R Clavicle"), 280),
	(b"Bip01 Neck", b"Neck", (b"Neck", b"Neck1", b"Neck2"), 315),
	(b"Bip01 Head", b"Head", (b"Head",), 2043),
	(b"Bip01 Jaw", b"Jaw", (b"Jaw",), 1236),
	(b"Bip01 Ear L", b"Ear L", (b"Ear L",), 104),
	(b"Bip01 Ear R", b"Ear R", (b"Ear R",), 104),
	(b"Bip01 L UpperArm", b"L UpperArm", (b"L UpperArm",), 93),
	(b"Bip01 R UpperArm", b"R UpperArm", (b"R UpperArm",), 93),
	(b"Bip01 L Forearm", b"L Forearm", (b"L Forearm",), 65),
	(b"Bip01 R Forearm", b"R Forearm", (b"R Forearm",), 65),
	(b"Bip01 L Hand", b"L Hand", (b"L Hand", b"L Finger0"), 114),
	(b"Bip01 R Hand", b"R Hand", (b"R Hand", b"R Finger0"), 114),
	(b"Bip01 L Thigh", b"L Thigh", (b"L Thigh",), 115),
	(b"Bip01 R Thigh", b"R Thigh", (b"R Thigh",), 95),
	(b"Bip01 L Calf", b"L Calf", (b"L Calf",), 66),
	(b"Bip01 R Calf", b"R Calf", (b"R Calf",), 66),
	(b"Bip01 L Foot", b"L Foot", (b"L HorseLink", b"L Foot", b"L Toe0"), 218),
	(b"Bip01 R Foot", b"R Foot", (b"R HorseLink", b"R Foot", b"R Toe0"), 218),
	(b"Bip01 Tail01", b"Tail01", (b"Tail01",), 630),
	(b"Bip01 Tail02", b"Tail02",
		(b"Tail02", b"Tail03", b"Tail04", b"Tail05"), 1746),
)
PHYSICAL_SHAPES = {b"Horse Body", b"Horse Eyes", b"Horse Tail"}
COLLISION_MATERIAL = 0
MOUNT_NODE_SOURCE = b"Saddle"
MOUNT_NODE = b"DrvHorseSaddle"


#blend keys in frames at 30 fps. the engine takes the longer of the outgoing
#clip's blend out and the incoming clip's blend in, a special idle eases from the
#current pose over its blend in, so every clip the plugin plays over the gait is
#keyed here and the straight gaits keep the 0.2 s default between themselves
BLEND_KEY_FRAMES = {
	"locomotion/mtleft.kf": 20, "locomotion/mtright.kf": 20,
	"locomotion/mtfastleft.kf": 20, "locomotion/mtfastright.kf": 20,
	"locomotion/mtjumploopleft.kf": 20, "locomotion/mtjumploopright.kf": 20,
	"locomotion/mtdodgeleft.kf": 20, "locomotion/mtdodgeright.kf": 20,
	"locomotion/mtjumploopbackward.kf": 20, "locomotion/mtdodgeback.kf": 20,
	"actions/turn_left.kf": 20, "actions/turn_right.kf": 20,
	"actions/walk_start.kf": 10, "actions/walk_end_left.kf": 10,
	"actions/walk_end_right.kf": 10,
	"actions/walk_left_135.kf": 15, "actions/walk_right_135.kf": 15,
	"actions/walk_left_180.kf": 15, "actions/walk_right_180.kf": 15,
	"actions/trot_left_135.kf": 15, "actions/trot_right_135.kf": 15,
	"actions/canter_left_135.kf": 15, "actions/canter_right_135.kf": 15,
	"actions/turn_neigh_left.kf": 12, "actions/turn_neigh_right.kf": 12,
	"actions/neigh.kf": 8,
	"actions/attack_front_legs.kf": 6, "actions/attack_back_leg.kf": 6,
	"actions/attack_back_legs.kf": 6, "actions/attack_back_leg_right.kf": 6,
	"attackleft.kf": 6, "attackright.kf": 6, "attackpower.kf": 6,
	"tether/head_shake.kf": 10, "tether/look.kf": 10, "tether/look_opp.kf": 10,
	"tether/step.kf": 10, "tether/eat.kf": 10, "tether/drink.kf": 10,
	"tether/idle_hop.kf": 10, "tether/sleep.kf": 10,
}


def text_keys_for(output_name):
	keys = ANIMATION_TEXT_KEYS.get(output_name, ())
	frames = BLEND_KEY_FRAMES.get(output_name)
	if frames:
		keys = ((0.0, b"BlendIn: %d" % frames),
			(0.0, b"BlendOut: %d" % frames), *keys)
	return keys


def read_nif(path):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	return data


def write_nif(data, path):
	output = BytesIO()
	data.write(output)
	path.parent.mkdir(parents=True, exist_ok=True)
	path.write_bytes(output.getvalue())


def node(name):
	result = NifFormat.NiNode()
	result.name = name
	result.flags = 14
	result.translation.x = 0.0
	result.translation.y = 0.0
	result.translation.z = 0.0
	result.rotation.set_identity()
	result.scale = 1.0
	return result


def set_child(parent, child):
	parent.num_children = 1
	parent.children.update_size()
	parent.children[0] = child


def rotate_x_forward_to_y(node_object):
	rotation = node_object.rotation
	rotation.m_11 = 0.0
	rotation.m_12 = 1.0
	rotation.m_13 = 0.0
	rotation.m_21 = -1.0
	rotation.m_22 = 0.0
	rotation.m_23 = 0.0
	rotation.m_31 = 0.0
	rotation.m_32 = 0.0
	rotation.m_33 = 1.0


def rotate_vector(vector, transform):
	rotated = vector * transform
	vector.x = rotated.x
	vector.y = rotated.y
	vector.z = rotated.z


def creature_forward_transform():
	forward = node(b"")
	rotate_x_forward_to_y(forward)
	return forward.get_transform()


def bake_root_interpolator(interpolator):
	#left-multiply by the fixed +90 z quaternion without changing key hemispheres
	def rotate_quaternion(rotation):
		w, x, y, z = rotation.w, rotation.x, rotation.y, rotation.z
		half = math.sqrt(0.5)
		rotation.w = (w - z) * half
		rotation.x = (x - y) * half
		rotation.y = (x + y) * half
		rotation.z = (w + z) * half

	data = interpolator.data
	if data and (data.rotation_type not in (0, 1, 2)
			or (data.translations.num_keys and data.translations.interpolation != 1)):
		raise RuntimeError("unsupported horse root key interpolation")
	transform = creature_forward_transform()
	rotate_vector(interpolator.translation, transform)
	rotate_quaternion(interpolator.rotation)
	if data:
		for key in data.quaternion_keys:
			rotate_quaternion(key.value)
		for key in data.translations.keys:
			rotate_vector(key.value, transform)


def bake_body_forward_axis(data, transform):
	root = data.roots[0]
	for child in root.children:
		if isinstance(child, NifFormat.NiNode):
			child.set_transform(child.get_transform() * transform)
	for shape in root.children:
		if not isinstance(shape, NifFormat.NiTriShape):
			continue
		for values in (shape.data.vertices, shape.data.normals,
				shape.data.tangents, shape.data.bitangents):
			for value in values:
				rotate_vector(value, transform)
		shape.data.update_center_radius()
		shape.update_bind_position()
		shape.update_skin_center_radius()


def add_transform_controller(target):
	if target.controller is not None:
		raise RuntimeError(f"skeleton node already has a controller: {target.name!r}")
	controller = NifFormat.NiTransformController()
	controller.flags = 76
	controller.frequency = 1.0
	controller.phase = 0.0
	controller.start_time = FLOAT_MAX
	controller.stop_time = -FLOAT_MAX
	controller.target = target
	target.controller = controller


def add_transform_controllers(nodes):
	for name in ANIMATED_BONES:
		target = nodes.get(name)
		if target is None:
			raise RuntimeError(f"HAP skeleton is missing animated node {name!r}")
		add_transform_controller(target)


def set_box_inertia(body, span):
	x, y, z = [float(value) / UNITS_PER_HAVOK for value in span]
	inertia = body.inertia
	inertia.m_11 = body.mass / 12.0 * (y * y + z * z)
	inertia.m_22 = body.mass / 12.0 * (x * x + z * z)
	inertia.m_33 = body.mass / 12.0 * (x * x + y * y)
	for field in ("m_12", "m_13", "m_14", "m_21", "m_23", "m_24",
			"m_31", "m_32", "m_34"):
		setattr(inertia, field, 0.0)


def set_vector(target, values):
	target.x, target.y, target.z = [float(value) for value in values]


def unit_vector(values):
	values = np.array(values, dtype=float)
	length = float(np.linalg.norm(values))
	if length < 1e-6:
		raise RuntimeError("collision capsule has no axis")
	return values / length


def collision_frame(first_point, second_point):
	twist = unit_vector(np.array(second_point) - np.array(first_point))
	reference = np.array((0.0, 0.0, 1.0))
	if abs(float(np.dot(twist, reference))) > 0.9:
		reference = np.array((0.0, 1.0, 0.0))
	plane = unit_vector(np.cross(reference, twist))
	motor = unit_vector(np.cross(twist, plane))
	return twist, plane, motor


def add_blend_controller(target):
	transform = target.controller
	if not isinstance(transform, NifFormat.NiTransformController):
		raise RuntimeError(f"collision node has no transform controller: {target.name!r}")
	controller = NifFormat.bhkBlendController()
	controller.next_controller = transform
	controller.flags = 76
	controller.frequency = 1.0
	controller.phase = 0.0
	controller.start_time = FLOAT_MAX
	controller.stop_time = -FLOAT_MAX
	controller.target = target
	controller.unknown_integer = 0
	controller.unknown_int = 0
	target.controller = controller


def make_capsule_body(root, target, first_point, second_point, radius, mass,
		part_number):
	shape = NifFormat.bhkCapsuleShape()
	shape.material.material = COLLISION_MATERIAL
	shape.radius = radius
	set_vector(shape.first_point, first_point)
	shape.radius_1 = radius
	set_vector(shape.second_point, second_point)
	shape.radius_2 = radius

	body = NifFormat.bhkRigidBody()
	body.shape = shape
	body.havok_col_filter.layer = LAYER_BIPED
	body.havok_col_filter_copy.layer = LAYER_BIPED
	set_body_fields(body, mass)
	for collision_filter in (body.havok_col_filter, body.havok_col_filter_copy):
		collision_filter.flags_and_part_number = part_number
	body.linear_damping = 0.1
	body.angular_damping = 0.05
	body.friction = 0.6
	body.max_linear_velocity = 1068.0
	body.max_angular_velocity = 31.57
	body.solver_deactivation = 2
	set_vector(body.center, (np.array(first_point) + np.array(second_point)) * 0.5)
	span = (np.abs(np.array(second_point) - np.array(first_point))
		+ radius * 2.0) * UNITS_PER_HAVOK
	set_box_inertia(body, span)
	_scale, rotation, translation = target.get_transform(
		root).get_scale_quat_translation()
	body.rotation.w = rotation.w
	body.rotation.x = rotation.x
	body.rotation.y = rotation.y
	body.rotation.z = rotation.z
	body.translation.x = translation.x / UNITS_PER_HAVOK
	body.translation.y = translation.y / UNITS_PER_HAVOK
	body.translation.z = translation.z / UNITS_PER_HAVOK
	blend_object(target, body)
	add_blend_controller(target)
	return body


def add_ragdoll_constraint(root, child_body, parent_body, first_point,
		second_point, child_name):
	constraint = NifFormat.bhkRagdollConstraint()
	constraint.num_entities = 2
	constraint.entities.update_size()
	constraint.entities[0] = child_body
	constraint.entities[1] = parent_body
	constraint.priority = 1
	descriptor = constraint.ragdoll
	set_vector(descriptor.pivot_a, (0.0, 0.0, 0.0))
	twist, plane, motor = collision_frame(first_point, second_point)
	set_vector(descriptor.twist_a, twist)
	set_vector(descriptor.plane_a, plane)
	set_vector(descriptor.motor_a, motor)
	angle = math.radians(20.0 if b"Spine" in child_name else 30.0)
	if b"Jaw" in child_name:
		angle = math.radians(10.0)
	elif b"Ear" in child_name or b"Tail02" in child_name:
		angle = math.radians(35.0)
	descriptor.cone_max_angle = angle
	descriptor.plane_min_angle = -angle
	descriptor.plane_max_angle = angle
	descriptor.twist_min_angle = -min(angle, math.radians(20.0))
	descriptor.twist_max_angle = min(angle, math.radians(20.0))
	descriptor.max_friction = 20.0
	descriptor.enable_motor = False
	descriptor.update_a_b(constraint.get_transform_a_b(root))
	set_vector(descriptor.motor_b, np.cross(
		np.array((descriptor.twist_b.x, descriptor.twist_b.y, descriptor.twist_b.z)),
		np.array((descriptor.plane_b.x, descriptor.plane_b.y, descriptor.plane_b.z))))
	return constraint


def add_hinge_constraint(root, child_body, parent_body, first_point,
		second_point, child_name):
	constraint = NifFormat.bhkLimitedHingeConstraint()
	constraint.num_entities = 2
	constraint.entities.update_size()
	constraint.entities[0] = child_body
	constraint.entities[1] = parent_body
	constraint.priority = 1
	descriptor = constraint.limited_hinge
	set_vector(descriptor.pivot_a, (0.0, 0.0, 0.0))
	twist, plane, _motor = collision_frame(first_point, second_point)
	perpendicular_2 = -twist
	perpendicular_1 = unit_vector(np.cross(perpendicular_2, plane))
	set_vector(descriptor.axle_a, plane)
	set_vector(descriptor.perp_2_axle_in_a_1, perpendicular_1)
	set_vector(descriptor.perp_2_axle_in_a_2, perpendicular_2)
	descriptor.min_angle = math.radians(-25.0 if b"Hand" in child_name
		or b"Foot" in child_name else -45.0)
	descriptor.max_angle = math.radians(45.0)
	descriptor.max_friction = 20.0
	descriptor.enable_motor = False
	descriptor.update_a_b(constraint.get_transform_a_b(root))
	b_axle = np.array((descriptor.axle_b.x, descriptor.axle_b.y,
		descriptor.axle_b.z))
	b_perpendicular_2 = np.array((descriptor.perp_2_axle_in_b_2.x,
		descriptor.perp_2_axle_in_b_2.y, descriptor.perp_2_axle_in_b_2.z))
	set_vector(descriptor.perp_2_axle_in_b_1,
		unit_vector(np.cross(b_perpendicular_2, b_axle)))
	return constraint


def add_collision(root, nodes, bound, bsx):
	set_vector(bound.center, CONTROLLER_BOUND_CENTER)
	set_vector(bound.dimensions, CONTROLLER_BOUND_HALF_EXTENTS)
	bsx.integer_data = 198
	bodies = {}
	specifications = {}
	for name, first_point, second_point, radius, mass, part_number in COLLISION_CAPSULES:
		target = nodes.get(name)
		if target is None:
			raise RuntimeError(f"collision node is absent: {name!r}")
		bodies[name] = make_capsule_body(root, target, first_point, second_point,
			radius, mass, part_number)
		specifications[name] = (first_point, second_point)
	for child_name, parent_name, kind in COLLISION_JOINTS:
		first_point, second_point = specifications[child_name]
		if kind == "ragdoll":
			constraint = add_ragdoll_constraint(root, bodies[child_name],
				bodies[parent_name], first_point, second_point, child_name)
		elif kind == "hinge":
			constraint = add_hinge_constraint(root, bodies[child_name],
				bodies[parent_name], first_point, second_point, child_name)
		else:
			raise RuntimeError(f"unknown collision joint type: {kind}")
		child_body = bodies[child_name]
		child_body.num_constraints = 1
		child_body.constraints.update_size()
		child_body.constraints[0] = constraint


def rename_animated_nodes(data, allowed_missing=()):
	nodes = named_nodes(data)
	for source_name, destination_name in CREATURE_BONE_NAMES.items():
		target = nodes.get(source_name)
		if target is None:
			if source_name in allowed_missing:
				continue
			raise RuntimeError(f"HAP asset is missing animated node {source_name!r}")
		if destination_name in nodes:
			raise RuntimeError(f"HAP asset already contains {destination_name!r}")
		target.name = destination_name


def named_nodes(data):
	result = {}
	for block in data.get_global_iterator():
		if not isinstance(block, NifFormat.NiNode) or not block.name:
			continue
		if block.name in result:
			raise RuntimeError(f"duplicate skeleton node: {block.name!r}")
		result[block.name] = block
	return result


def build_skeleton(source, destination):
	data = read_nif(source)
	if len(data.roots) != 1 or not isinstance(data.roots[0], NifFormat.BSFadeNode):
		raise RuntimeError("unexpected HAP skeleton root")
	root = data.roots[0]
	if len(root.children) != 1 or root.children[0].name != b"CG":
		raise RuntimeError("unexpected HAP skeleton hierarchy")
	if b"Bip01" in named_nodes(data) or b"Bip01 NonAccum" in named_nodes(data):
		raise RuntimeError("HAP skeleton already has actor wrapper nodes")
	bsx = [extra for extra in root.extra_data_list
		if isinstance(extra, NifFormat.BSXFlags)]
	if len(bsx) != 1 or bsx[0].integer_data != 16:
		raise RuntimeError("unexpected HAP creature-skeleton BSX flags")
	bound = next((extra for extra in root.extra_data_list
		if isinstance(extra, NifFormat.BSBound)), None)
	if bound is None:
		raise RuntimeError("HAP skeleton has no BSBound")

	cg = root.children[0]
	add_transform_controllers(named_nodes(data))
	rename_animated_nodes(data)
	nodes = named_nodes(data)
	if MOUNT_NODE in nodes or MOUNT_NODE_SOURCE not in nodes:
		raise RuntimeError("HAP skeleton has an invalid mount socket")
	nodes[MOUNT_NODE_SOURCE].name = MOUNT_NODE
	#ragdoll reference setup replaces NonAccum with its parent's transform
	#(0xC7BCB0); keep the imported basis on the first physical bone instead
	cg.set_transform(cg.get_transform() * creature_forward_transform())
	non_accum = node(b"Bip01 NonAccum")
	set_child(non_accum, cg)
	bip = node(b"Bip01")
	set_child(bip, non_accum)
	set_child(root, bip)
	add_transform_controller(bip)
	add_transform_controller(non_accum)

	add_collision(root, named_nodes(data), bound, bsx[0])
	extras = [bound, bsx[0]] + [extra for extra in root.extra_data_list
		if extra not in (bound, bsx[0])]
	root.num_extra_data_list = len(extras)
	root.extra_data_list.update_size()
	for index, extra in enumerate(extras):
		root.extra_data_list[index] = extra
	write_nif(data, destination)


def add_transform_control(sequence, node_name, priority, rotation, translations=()):
	block = sequence.add_controlled_block()
	block.node_name = node_name
	block.property_type = b""
	block.controller_type = b"NiTransformController"
	block.variable_1 = b""
	block.variable_2 = b""
	block.priority = priority
	interpolator = NifFormat.NiTransformInterpolator()
	interpolator.translation.x = 0.0
	interpolator.translation.y = 0.0
	interpolator.translation.z = 0.0
	interpolator.rotation.w = rotation[0]
	interpolator.rotation.x = rotation[1]
	interpolator.rotation.y = rotation[2]
	interpolator.rotation.z = rotation[3]
	interpolator.scale = 1.0
	transform = NifFormat.NiTransformData()
	if translations:
		transform.translations.num_keys = len(translations)
		transform.translations.interpolation = NifFormat.KeyType.LINEARKEY
		transform.translations.keys.update_size()
		for key, (time, value) in zip(transform.translations.keys, translations):
			key.time = time
			key.value.x = value[0]
			key.value.y = value[1]
			key.value.z = value[2]
	interpolator.data = transform
	block.interpolator = interpolator
	return block


def build_animation(source, destination, sequence_name, priority, root_motion,
		bip_rotation, loop, text_keys,
		non_accum_rotation=(1.0, 0.0, 0.0, 0.0)):
	data = read_nif(source)
	if len(data.roots) != 1 or not isinstance(
		data.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError(f"unexpected HAP animation: {source.name}")
	sequence = data.roots[0]
	sequence.name = sequence_name
	sequence.target_name = b"Bip01"
	sequence.cycle_type = (NifFormat.CycleType.CYCLELOOP if loop
		else NifFormat.CycleType.CYCLECLAMP)
	for block in sequence.controlled_blocks:
		if block.node_name not in CREATURE_BONE_NAMES:
			raise RuntimeError(f"animation contains unknown HAP bone {block.node_name!r}")
		block.node_name = CREATURE_BONE_NAMES[block.node_name]
		block.priority = priority
		if block.node_name == b"Bip01 Spine0":
			bake_root_interpolator(block.interpolator)
	if root_motion:
		pose_stop = float(sequence.stop_time)
		loop_stop = pose_stop + ROOT_HOLD_SECONDS
		add_transform_control(sequence, b"Bip01", priority,
			bip_rotation, (
			(0.0, (0.0, 0.0, 0.0)),
			(pose_stop, (0.0, root_motion, 0.0)),
			(loop_stop, (0.0, root_motion, 0.0)),
		))
		sequence.controlled_blocks.insert(0, sequence.controlled_blocks.pop())
		sequence.stop_time = loop_stop
		if sequence.text_keys is None or sequence.text_keys.num_text_keys < 1:
			raise RuntimeError("walk animation has no end text key")
		sequence.text_keys.text_keys[-1].time = loop_stop
	if sequence.text_keys is None:
		raise RuntimeError("animation has no text-key data")
	entries = ((float(sequence.start_time), b"start"), *text_keys,
		(float(sequence.stop_time), b"end"))
	if any(time < sequence.start_time or time > sequence.stop_time
			for time, _ in entries):
		raise RuntimeError(f"animation text key lies outside {source.name}")
	if any(entries[index][0] > entries[index + 1][0]
			for index in range(len(entries) - 1)):
		raise RuntimeError(f"animation text keys are not ordered for {source.name}")
	if text_keys:
		sequence.text_keys.num_text_keys = len(entries)
		sequence.text_keys.text_keys.update_size()
		for key, (time, value) in zip(sequence.text_keys.text_keys, entries):
			key.time = time
			key.value = value
	elif sequence.text_keys.num_text_keys != 2 \
			or sequence.text_keys.text_keys[0].value != b"start" \
			or sequence.text_keys.text_keys[-1].value != b"end":
		raise RuntimeError(f"animation has unexpected source text keys: {source.name}")
	add_transform_control(sequence, b"Bip01 NonAccum", priority, non_accum_rotation)
	write_nif(data, destination)


def canonical_triangle(triangle):
	a, b, c = [int(value) for value in triangle]
	return min((a, b, c), (b, c, a), (c, a, b))


def vertex_weights_by_name(shape):
	skin = shape.skin_instance
	weights = [dict() for _ in range(shape.data.num_vertices)]
	for bone, bone_data in zip(skin.bones, skin.data.bone_list):
		for vertex_weight in bone_data.vertex_weights:
			weights[vertex_weight.index][bone.name] = float(vertex_weight.weight)
	return weights


def triangle_body_parts(shape):
	weights = vertex_weights_by_name(shape)
	parts = []
	for triangle in shape.data.get_triangles():
		scores = {
			part: sum(sum(weights[vertex].get(bone, 0.0) for bone in bones)
				for vertex in triangle) / 3.0
			for part, bones in BODY_PART_BONES.items()
		}
		part, score = max(scores.items(), key=lambda item: (item[1], -item[0]))
		parts.append(part if score >= BODY_PART_MIN_WEIGHT else 0)
	return parts


def set_partition_flags(skin):
	blocks = skin.skin_partition.skin_partition_blocks
	for index, (part, block) in enumerate(zip(skin.partitions, blocks)):
		part.part_flag.pf_editor_visible = 1
		part.part_flag.pf_start_net_boneset = int(
			index == 0 or tuple(block.bones) != tuple(blocks[index - 1].bones))


def partition_shape(shape):
	skin = shape.skin_instance
	if not isinstance(skin, NifFormat.BSDismemberSkinInstance):
		raise RuntimeError(f"{shape.name!r} has no dismember skin instance")
	triangles = list(shape.data.get_triangles())
	parts = triangle_body_parts(shape)
	if len(parts) != len(triangles):
		raise RuntimeError(f"{shape.name!r} has an incomplete body-part map")
	if len(set(parts)) > 1:
		lost_weight = shape.update_skin_partition(
			maxbonesperpartition=18,
			maxbonespervertex=4,
			stripify=False,
			triangles=triangles,
			trianglepartmap=parts,
		)
		if lost_weight != 0.0:
			raise RuntimeError(
				f"{shape.name!r} lost skin weight while partitioning: {lost_weight}")
	else:
		for partition in skin.partitions:
			partition.body_part = parts[0]
	set_partition_flags(skin)


def build_body_partitions(data):
	shapes = [block for block in data.get_global_iterator()
		if isinstance(block, NifFormat.NiTriShape) and block.name in SHAPE_NAMES]
	if {shape.name for shape in shapes} != SHAPE_NAMES:
		raise RuntimeError("creature body lost horse geometry before partitioning")
	for shape in shapes:
		partition_shape(shape)


def build_body(source, destination, forward_transform):
	data = read_nif(source)
	rename_animated_nodes(data, (b"CG",))
	bake_body_forward_axis(data, forward_transform)
	build_body_partitions(data)
	write_nif(data, destination)


def rotated_bounds(report_path):
	report = json.loads(report_path.read_text(encoding="utf-8"))
	if not report.get("passed"):
		raise RuntimeError("horse validation report does not pass")
	bounds = report["body"]["bounds"]
	minimum = bounds["minimum"]
	maximum = bounds["maximum"]
	return (
		math.floor(minimum[1]), math.floor(minimum[0]),
		0 if abs(minimum[2]) < 0.001 else math.floor(minimum[2]),
		math.ceil(maximum[1]), math.ceil(maximum[0]),
		0 if abs(maximum[2]) < 0.001 else math.ceil(maximum[2]),
	)


def close(left, right, tolerance=1e-5):
	return abs(left - right) <= tolerance


def vector_values(vector):
	return np.array((vector.x, vector.y, vector.z), dtype=float)


def validate_frame(vectors, label):
	for vector in vectors:
		if not close(float(np.linalg.norm(vector)), 1.0, 0.0002):
			raise RuntimeError(f"collision joint has a non-unit axis: {label}")
	for left in range(len(vectors)):
		for right in range(left + 1, len(vectors)):
			if abs(float(np.dot(vectors[left], vectors[right]))) > 0.0002:
				raise RuntimeError(f"collision joint axes are not orthogonal: {label}")


def locomotion_root_motion(report_path, clip_name, source_name):
	report = json.loads(report_path.read_text(encoding="utf-8"))
	if report.get("schema") != "drivables-hap-horse-spike-v1":
		raise RuntimeError("horse build report has an unexpected schema")
	clip = report.get("clips", {}).get(clip_name, {})
	if clip.get("source") != source_name:
		raise RuntimeError(
			f"horse {clip_name} was not built from the translating {source_name} clip")
	motion = clip.get("root_motion", {})
	distance = float(motion.get("creature_forward_distance_units", 0.0))
	base_delta = motion.get("base_delta_units", [])
	if len(base_delta) != 3 or not all(math.isfinite(value) for value in base_delta):
		raise RuntimeError(f"horse {clip_name} has invalid source root motion")
	if not distance or not close(base_delta[0], distance, 0.001) \
			or abs(base_delta[1]) > 0.01 or abs(base_delta[2]) > 0.01:
		raise RuntimeError(f"horse {clip_name} root motion changed: {base_delta!r}")
	expected_distance = (EXPECTED_WALK_DISTANCE if clip_name == "walk"
		else EXPECTED_BACKWARD_DISTANCE if clip_name == "walk_back"
		else EXPECTED_TROT_DISTANCE if clip_name == "trot" else 0.0)
	if expected_distance and not close(distance, expected_distance, 0.05):
		raise RuntimeError(f"horse {clip_name} distance changed: {distance!r}")
	duration = float(clip.get("seconds", 0.0))
	if duration <= 0.0:
		raise RuntimeError(f"horse {clip_name} has an invalid duration")
	return {
		"distance_units": distance,
		"pose_duration_seconds": duration,
		"speed_units_per_second": distance / duration,
		"axis": "+Y" if distance > 0.0 else "-Y",
	}


def validate_stripped_clip(report_path, clip_name, source_name, loop,
		vertical=False):
	report = json.loads(report_path.read_text(encoding="utf-8"))
	if report.get("schema") != "drivables-hap-horse-spike-v1":
		raise RuntimeError("horse build report has an unexpected schema")
	clip = report.get("clips", {}).get(clip_name, {})
	if clip.get("source") != source_name:
		raise RuntimeError(f"horse {clip_name} source changed")
	expected_cycle = "CYCLE_LOOP" if loop else "CYCLE_CLAMP"
	if clip.get("cycle_type") != expected_cycle:
		raise RuntimeError(f"horse {clip_name} has the wrong cycle type")
	if not clip.get("source_planar_root_removed"):
		raise RuntimeError(f"horse {clip_name} retained planar root motion")
	if bool(clip.get("source_vertical_root_removed")) != vertical:
		raise RuntimeError(f"horse {clip_name} has the wrong vertical-root policy")
	ranges = clip.get("root_location_range", [])
	if len(ranges) != 2 or any(len(values) != 3 for values in ranges):
		raise RuntimeError(f"horse {clip_name} has invalid root ranges")
	maximum_axis = 3 if vertical else 2
	if any(abs(float(ranges[1][axis]) - float(ranges[0][axis])) > 0.01
			for axis in range(maximum_axis)):
		raise RuntimeError(f"horse {clip_name} still has keyed root trajectory")


def validate_skeleton(path):
	data = read_nif(path)
	if data.version != 0x14020007 or data.user_version != 11 or data.user_version_2 != 34:
		raise RuntimeError("creature skeleton is not an FNV NIF")
	if len(data.roots) != 1 or not isinstance(data.roots[0], NifFormat.BSFadeNode):
		raise RuntimeError("creature skeleton has the wrong root")
	root = data.roots[0]
	if len(root.children) != 1 or root.children[0].name != b"Bip01":
		raise RuntimeError("creature skeleton has no Bip01 wrapper")
	bip = root.children[0]
	if len(bip.children) != 1 or bip.children[0].name != b"Bip01 NonAccum":
		raise RuntimeError("creature skeleton has no NonAccum wrapper")
	non_accum = bip.children[0]
	if len(non_accum.children) != 1 or non_accum.children[0].name != b"Bip01 Spine0":
		raise RuntimeError("creature skeleton lost the horse hierarchy")
	identity = (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)
	for label, target, expected_rotation in (
			("Bip01", bip, identity), ("Bip01 NonAccum", non_accum, identity)):
		actual_rotation = (
			target.rotation.m_11, target.rotation.m_12, target.rotation.m_13,
			target.rotation.m_21, target.rotation.m_22, target.rotation.m_23,
			target.rotation.m_31, target.rotation.m_32, target.rotation.m_33,
		)
		if not all(close(actual, expected)
				for actual, expected in zip(actual_rotation, expected_rotation)):
			raise RuntimeError(f"creature skeleton has the wrong rotation on {label}")
		if any(not close(getattr(target.translation, axis), 0.0) for axis in "xyz"):
			raise RuntimeError(f"creature skeleton has translation on {label}")
	extras = list(root.extra_data_list)
	if len(extras) < 2 or not isinstance(extras[0], NifFormat.BSBound) \
			or not isinstance(extras[1], NifFormat.BSXFlags):
		raise RuntimeError("creature skeleton extras are not in vanilla creature order")
	bound = extras[0]
	if not all(close(actual, expected) for actual, expected in zip(
			(bound.center.x, bound.center.y, bound.center.z),
			CONTROLLER_BOUND_CENTER)) or not all(close(actual, expected)
			for actual, expected in zip(
				(bound.dimensions.x, bound.dimensions.y, bound.dimensions.z),
				CONTROLLER_BOUND_HALF_EXTENTS)):
		raise RuntimeError("creature controller bound changed")
	bsx = next((extra for extra in root.extra_data_list
		if isinstance(extra, NifFormat.BSXFlags)), None)
	if bsx is None or bsx.integer_data != 198:
		raise RuntimeError("creature skeleton has the wrong BSX flags")
	nodes = named_nodes(data)
	if MOUNT_NODE not in nodes or MOUNT_NODE_SOURCE in nodes:
		raise RuntimeError("creature skeleton has the wrong mount socket")
	collision_names = {specification[0] for specification in COLLISION_CAPSULES}
	for name in (b"Bip01", b"Bip01 NonAccum") + tuple(CREATURE_BONE_NAMES.values()):
		controller = nodes[name].controller
		if name in collision_names:
			if not isinstance(controller, NifFormat.bhkBlendController) \
					or controller.flags != 76 or controller.target is not nodes[name] \
					or controller.frequency != 1.0 or controller.phase != 0.0 \
					or controller.start_time != FLOAT_MAX \
					or controller.stop_time != -FLOAT_MAX \
					or controller.unknown_integer != 0 or controller.unknown_int != 0:
				raise RuntimeError(f"creature skeleton has an invalid blend controller on {name!r}")
			controller = controller.next_controller
		if not isinstance(controller, NifFormat.NiTransformController) \
				or controller.flags != 76 or controller.target is not nodes[name] \
				or controller.interpolator is not None or controller.data is not None:
			raise RuntimeError(f"creature skeleton has an invalid controller on {name!r}")
	bodies = {}
	for name, first_point, second_point, radius, mass, part_number in COLLISION_CAPSULES:
		target = nodes[name]
		collision = target.collision_object
		if not isinstance(collision, NifFormat.bhkBlendCollisionObject) \
				or collision.target is not target or collision.flags != 41 \
				or not close(collision.unknown_float_1, 1.0) \
				or not close(collision.unknown_float_2, 1.0):
			raise RuntimeError(f"invalid collision object on {name!r}")
		body = collision.body
		if not isinstance(body, NifFormat.bhkRigidBody) \
				or body.havok_col_filter.layer != LAYER_BIPED \
				or body.havok_col_filter_copy.layer != LAYER_BIPED \
				or body.havok_col_filter.flags_and_part_number != part_number \
				or body.havok_col_filter_copy.flags_and_part_number != part_number \
				or body.motion_system != 6 or body.quality_type != 2 \
				or body.deactivator_type != 2 or body.solver_deactivation != 2 \
				or body.collision_response != 1 \
				or body.process_contact_callback_delay != 65535 \
				or not close(body.max_linear_velocity, 1068.0, 0.01) \
				or not close(body.max_angular_velocity, 31.57, 0.01) \
				or not close(body.mass, mass, 0.001):
			raise RuntimeError(f"invalid rigid-body settings on {name!r}")
		shape = body.shape
		if not isinstance(shape, NifFormat.bhkCapsuleShape) \
				or not close(shape.radius, radius) \
				or not close(shape.radius_1, radius) \
				or not close(shape.radius_2, radius) \
				or not all(close(actual, expected) for actual, expected in zip(
					(shape.first_point.x, shape.first_point.y, shape.first_point.z),
					first_point)) \
				or not all(close(actual, expected) for actual, expected in zip(
					(shape.second_point.x, shape.second_point.y, shape.second_point.z),
					second_point)):
			raise RuntimeError(f"collision capsule changed on {name!r}")
		_scale, rotation, translation = target.get_transform(
			root).get_scale_quat_translation()
		if not all(close(actual, expected) for actual, expected in zip(
				(body.translation.x, body.translation.y, body.translation.z),
				(translation.x / UNITS_PER_HAVOK, translation.y / UNITS_PER_HAVOK,
					translation.z / UNITS_PER_HAVOK))) \
				or not all(close(actual, expected) for actual, expected in zip(
					(body.rotation.w, body.rotation.x, body.rotation.y, body.rotation.z),
					(rotation.w, rotation.x, rotation.y, rotation.z))):
			raise RuntimeError(f"collision attachment changed on {name!r}")
		bodies[name] = body
	other_collision = [node_object.name for node_object in nodes.values()
		if node_object.name not in collision_names and node_object.collision_object is not None]
	if other_collision:
		raise RuntimeError(f"creature skeleton has unexpected collision nodes: {other_collision!r}")
	joint_types = {}
	for child_name, parent_name, kind in COLLISION_JOINTS:
		child_body = bodies[child_name]
		if child_body.num_constraints != 1 or len(child_body.constraints) != 1:
			raise RuntimeError(f"collision body has no parent joint: {child_name!r}")
		constraint = child_body.constraints[0]
		expected_type = (NifFormat.bhkRagdollConstraint if kind == "ragdoll"
			else NifFormat.bhkLimitedHingeConstraint)
		if not isinstance(constraint, expected_type) or constraint.num_entities != 2 \
				or constraint.entities[0] is not child_body \
				or constraint.entities[1] is not bodies[parent_name] \
				or constraint.priority != 1:
			raise RuntimeError(f"invalid parent joint on {child_name!r}")
		descriptor = constraint.ragdoll if kind == "ragdoll" \
			else constraint.limited_hinge
		if any(not close(value, 0.0) for value in (
				descriptor.pivot_a.x, descriptor.pivot_a.y, descriptor.pivot_a.z)):
			raise RuntimeError(f"invalid child pivot on {child_name!r}")
		transform = constraint.get_transform_a_b(root)
		expected_pivot = ((UNITS_PER_HAVOK * descriptor.pivot_a.get_vector_3())
			* transform) / UNITS_PER_HAVOK
		if not all(close(actual, expected, 0.0002) for actual, expected in zip(
				(descriptor.pivot_b.x, descriptor.pivot_b.y, descriptor.pivot_b.z),
				(expected_pivot.x, expected_pivot.y, expected_pivot.z))):
			raise RuntimeError(f"invalid parent pivot on {child_name!r}")
		if kind == "ragdoll":
			validate_frame((vector_values(descriptor.twist_a),
				vector_values(descriptor.plane_a), vector_values(descriptor.motor_a)),
				f"{child_name!r} child")
			validate_frame((vector_values(descriptor.twist_b),
				vector_values(descriptor.plane_b), vector_values(descriptor.motor_b)),
				f"{child_name!r} parent")
			if descriptor.cone_max_angle <= 0.0 \
					or descriptor.plane_min_angle >= descriptor.plane_max_angle \
					or descriptor.twist_min_angle >= descriptor.twist_max_angle:
				raise RuntimeError(f"invalid ragdoll limits on {child_name!r}")
		else:
			validate_frame((vector_values(descriptor.axle_a),
				vector_values(descriptor.perp_2_axle_in_a_1),
				vector_values(descriptor.perp_2_axle_in_a_2)), f"{child_name!r} child")
			validate_frame((vector_values(descriptor.axle_b),
				vector_values(descriptor.perp_2_axle_in_b_1),
				vector_values(descriptor.perp_2_axle_in_b_2)), f"{child_name!r} parent")
			if descriptor.min_angle >= descriptor.max_angle:
				raise RuntimeError(f"invalid hinge limits on {child_name!r}")
		joint_types[child_name] = kind
	if bodies[b"Bip01 Spine0"].num_constraints != 0:
		raise RuntimeError("root collision body unexpectedly owns a constraint")
	constraints = [block for block in data.get_global_iterator()
		if isinstance(block, NifFormat.bhkConstraint)]
	blend_controllers = [block for block in data.get_global_iterator()
		if isinstance(block, NifFormat.bhkBlendController)]
	if len(constraints) != len(COLLISION_JOINTS) \
			or len(blend_controllers) != len(COLLISION_CAPSULES):
		raise RuntimeError("creature collision graph is not a connected N/N-1 tree")
	return root, nodes, {
		"root_target": "Bip01 Spine0",
		"layer": LAYER_BIPED,
		"capsules": len(COLLISION_CAPSULES),
		"bodies": len(bodies),
		"constraints": len(constraints),
		"ragdoll_constraints": sum(kind == "ragdoll" for kind in joint_types.values()),
		"hinge_constraints": sum(kind == "hinge" for kind in joint_types.values()),
		"blend_controllers": len(blend_controllers),
		"controller_bound": {
			"center": list(CONTROLLER_BOUND_CENTER),
			"half_extents": list(CONTROLLER_BOUND_HALF_EXTENTS),
		},
		"bsx": int(bsx.integer_data),
	}


def validate_body_partitions(shape):
	skin = shape.skin_instance
	if not isinstance(skin, NifFormat.BSDismemberSkinInstance) \
			or skin.skin_partition is None:
		raise RuntimeError(f"{shape.name!r} has no dismember partitions")
	blocks = skin.skin_partition.skin_partition_blocks
	if skin.num_partitions != len(skin.partitions) \
			or len(skin.partitions) != len(blocks):
		raise RuntimeError(f"{shape.name!r} has mismatched partition metadata")
	triangles = list(shape.data.get_triangles())
	parts = triangle_body_parts(shape)
	expected = Counter((canonical_triangle(triangle), part)
		for triangle, part in zip(triangles, parts))
	actual = Counter()
	part_counts = Counter()
	for index, (part, block) in enumerate(zip(skin.partitions, blocks)):
		part_type = int(part.body_part)
		mapped = list(block.get_mapped_triangles())
		part_counts[part_type] += len(mapped)
		actual.update((canonical_triangle(triangle), part_type) for triangle in mapped)
		expected_new_set = int(
			index == 0 or tuple(block.bones) != tuple(blocks[index - 1].bones))
		expected_flags = 1 | (expected_new_set << 8)
		if int(part.part_flag) != expected_flags:
			raise RuntimeError(
				f"{shape.name!r} partition {index} has flags {int(part.part_flag):#x}")
		if block.num_bones > 18 or block.num_weights_per_vertex != 4 \
				or block.num_strips != 0 or not block.has_vertex_map \
				or not block.has_vertex_weights or not block.has_faces \
				or not block.has_bone_indices:
			raise RuntimeError(f"{shape.name!r} partition {index} is not FNV-ready")
	if actual != expected:
		raise RuntimeError(f"{shape.name!r} body-part topology changed")
	expected_counts = EXPECTED_BODY_PART_TRIANGLES[shape.name]
	if dict(sorted(part_counts.items())) != expected_counts:
		raise RuntimeError(
			f"{shape.name!r} body-part counts changed: {dict(part_counts)!r}")
	return {
		"partitions": len(blocks),
		"triangles": {str(part): count
			for part, count in sorted(part_counts.items())},
	}


def validate_body(path, skeleton_root, skeleton_names):
	data = read_nif(path)
	if len(data.roots) != 1 or not isinstance(data.roots[0], NifFormat.NiNode):
		raise RuntimeError("creature body has the wrong root")
	shapes = [block for block in data.get_global_iterator()
		if isinstance(block, NifFormat.NiTriShape) and block.name in SHAPE_NAMES]
	if {shape.name for shape in shapes} != SHAPE_NAMES:
		raise RuntimeError("creature body lost horse geometry")
	partition_report = {}
	minimum = np.array((float("inf"),) * 3)
	maximum = np.array((float("-inf"),) * 3)
	for shape in shapes:
		skin = shape.skin_instance
		if skin is None:
			raise RuntimeError(f"{shape.name!r} has no skin instance")
		for index in range(len(skin.bones)):
			bone = skin.bones[index]
			if bone is None or bone.name not in skeleton_names:
				raise RuntimeError(f"{shape.name!r} has a bone absent from the skeleton")
			body_transform = bone.get_transform(data.roots[0])
			skeleton_transform = skeleton_names[bone.name].get_transform(skeleton_root)
			difference = np.max(np.abs(np.array(body_transform.as_list())
				- np.array(skeleton_transform.as_list())))
			if difference > 0.0002:
				raise RuntimeError(f"{shape.name!r} has a rotated bind mismatch on {bone.name!r}")
		vertices, _normals = shape.get_skin_deformation()
		points = np.array([(vertex.x, vertex.y, vertex.z) for vertex in vertices])
		raw_points = np.array([
			(vertex.x, vertex.y, vertex.z) for vertex in shape.data.vertices])
		if np.max(np.abs(points - raw_points)) > 0.0002:
			raise RuntimeError(f"{shape.name!r} does not reproduce its rotated bind pose")
		minimum = np.minimum(minimum, points.min(axis=0))
		maximum = np.maximum(maximum, points.max(axis=0))
		partition_report[shape.name.decode("ascii")] = validate_body_partitions(shape)
	if maximum[1] - minimum[1] <= (maximum[0] - minimum[0]) * 2.0:
		raise RuntimeError("creature body was not baked to +Y forward")
	return len(shapes), partition_report, {
		"minimum": minimum.tolist(),
		"maximum": maximum.tolist(),
	}


def validate_capsule_coverage(body_path, skeleton_path):
	body_data = read_nif(body_path)
	skeleton_data = read_nif(skeleton_path)
	body_root = body_data.roots[0]
	skeleton_root = skeleton_data.roots[0]
	skeleton_nodes = named_nodes(skeleton_data)
	source_to_target = {}
	target_nodes = {}
	for target_name, skeleton_name, source_names, _fitted_count in COLLISION_VERTEX_GROUPS:
		target_nodes[target_name] = skeleton_nodes[skeleton_name]
		for source_name in source_names:
			if source_name in source_to_target:
				raise RuntimeError(f"collision fit maps a bone twice: {source_name!r}")
			source_to_target[source_name] = target_name
	specifications = {name: (np.array(first_point), np.array(second_point), radius)
		for name, first_point, second_point, radius, _mass, _part_number
		in COLLISION_CAPSULES}
	inverse_transforms = {name: target.get_transform(
		skeleton_root).get_inverse() for name, target in target_nodes.items()}
	counts = {name: 0 for name in target_nodes}
	minimum_clearance = float("inf")
	total = 0
	for shape in body_data.get_global_iterator():
		if not isinstance(shape, NifFormat.NiTriShape) or shape.name not in PHYSICAL_SHAPES:
			continue
		if shape.skin_instance is None:
			raise RuntimeError(f"physical horse shape has no skin: {shape.name!r}")
		dominant_names = [None] * shape.data.num_vertices
		dominant_weights = [-1.0] * shape.data.num_vertices
		for bone, bone_data in zip(shape.skin_instance.bones,
				shape.skin_instance.data.bone_list):
			for vertex_weight in bone_data.vertex_weights:
				index = vertex_weight.index
				if vertex_weight.weight > dominant_weights[index] + 1e-7 \
						or (close(vertex_weight.weight, dominant_weights[index], 1e-7)
							and (dominant_names[index] is None or bone.name < dominant_names[index])):
					dominant_weights[index] = vertex_weight.weight
					dominant_names[index] = bone.name
		shape_transform = shape.get_transform(body_root)
		for index, vertex in enumerate(shape.data.vertices):
			target_name = source_to_target.get(dominant_names[index])
			if target_name is None:
				raise RuntimeError(
					f"physical vertex has no collision group: {shape.name!r} {index}")
			local = (vertex * shape_transform) * inverse_transforms[target_name]
			point = np.array((local.x, local.y, local.z)) / UNITS_PER_HAVOK
			first_point, second_point, radius = specifications[target_name]
			axis = second_point - first_point
			position = float(np.dot(point - first_point, axis) / np.dot(axis, axis))
			position = min(1.0, max(0.0, position))
			distance = float(np.linalg.norm(point - (first_point + position * axis)))
			clearance = (radius - distance) * UNITS_PER_HAVOK
			if clearance < 0.4998:
				raise RuntimeError(
					f"collision capsule misses {shape.name!r} vertex {index}: {clearance:.6f}")
			minimum_clearance = min(minimum_clearance, clearance)
			counts[target_name] += 1
			total += 1
	if total != 8185 or any(count == 0 for count in counts.values()):
		raise RuntimeError(f"collision-fit vertex groups changed: {counts!r}")
	return {
		"physical_vertices": total,
		"covered_vertices": total,
		"minimum_clearance_units": minimum_clearance,
		"groups": {name.decode("ascii"): count for name, count in counts.items()},
	}


def transform_values(interpolator):
	return (
		(interpolator.translation.x, interpolator.translation.y,
			interpolator.translation.z),
		(interpolator.rotation.w, interpolator.rotation.x,
			interpolator.rotation.y, interpolator.rotation.z),
		interpolator.scale,
	)


def validate_animation(path, sequence_name, priority, skeleton_names,
		root_motion, bip_rotation, loop, text_keys, non_accum_rotation):
	data = read_nif(path)
	if len(data.roots) != 1 or not isinstance(
		data.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError(f"{path.name} is not an animation KF")
	sequence = data.roots[0]
	if sequence.name != sequence_name or sequence.target_name != b"Bip01":
		raise RuntimeError(f"{path.name} has the wrong animation group metadata")
	expected_cycle = (NifFormat.CycleType.CYCLELOOP if loop
		else NifFormat.CycleType.CYCLECLAMP)
	if sequence.cycle_type != expected_cycle:
		raise RuntimeError(f"{path.name} has the wrong cycle type")
	links = {}
	for block in sequence.controlled_blocks:
		if block.node_name not in skeleton_names or block.priority != priority:
			raise RuntimeError(f"{path.name} has an invalid controller link")
		if block.node_name in links:
			raise RuntimeError(f"{path.name} controls {block.node_name!r} twice")
		if block.controller_type != b"NiTransformController" \
				or not isinstance(block.interpolator, NifFormat.NiTransformInterpolator):
			raise RuntimeError(f"{path.name} has an invalid transform control")
		links[block.node_name] = block
	expected_names = set(CREATURE_BONE_NAMES.values()) | {b"Bip01 NonAccum"}
	if root_motion:
		expected_names.add(b"Bip01")
	if set(links) != expected_names:
		raise RuntimeError(f"{path.name} has the wrong controlled-node set")
	if sequence.controlled_blocks[-1].node_name != b"Bip01 NonAccum" \
			or (root_motion and sequence.controlled_blocks[0].node_name != b"Bip01"):
		raise RuntimeError(f"{path.name} has the wrong accumulation-control order")
	if sequence.text_keys is None \
			or sequence.text_keys.num_text_keys != len(text_keys) + 2:
		raise RuntimeError(f"{path.name} lost its animation text keys")
	keys = sequence.text_keys.text_keys
	expected_text_keys = ((float(sequence.start_time), b"start"), *text_keys,
		(float(sequence.stop_time), b"end"))
	if any(key.value != expected_value or not close(key.time, expected_time)
			for key, (expected_time, expected_value)
			in zip(keys, expected_text_keys)):
		raise RuntimeError(f"{path.name} has invalid text keys")
	non_accum = links[b"Bip01 NonAccum"].interpolator
	translation, rotation, scale = transform_values(non_accum)
	if any(not close(value, 0.0) for value in translation) \
			or any(not close(value, expected) for value, expected in zip(
				rotation, non_accum_rotation)) or not close(scale, 1.0) \
			or not isinstance(non_accum.data, NifFormat.NiTransformData) \
			or non_accum.data.num_rotation_keys != 0 \
			or non_accum.data.translations.num_keys != 0 \
			or non_accum.data.scales.num_keys != 0:
		raise RuntimeError(f"{path.name} has an invalid NonAccum control")
	report = {
		"duration_seconds": sequence.stop_time - sequence.start_time,
		"controlled_nodes": len(links),
		"text_keys": [
			{"time": float(key.time), "value": key.value.decode("ascii")}
			for key in keys
		],
	}
	if not root_motion:
		if b"Bip01" in links:
			raise RuntimeError(f"{path.name} unexpectedly accumulates root motion")
		return report
	root = links[b"Bip01"].interpolator
	translation, rotation, scale = transform_values(root)
	if any(not close(value, 0.0) for value in translation) \
			or any(not close(value, expected) for value, expected in zip(
				rotation, bip_rotation)) or not close(scale, 1.0) \
			or not isinstance(root.data, NifFormat.NiTransformData) \
			or root.data.num_rotation_keys != 0 or root.data.scales.num_keys != 0:
		raise RuntimeError(f"{path.name} has an invalid Bip01 accumulation control")
	translations = root.data.translations
	if translations.num_keys != 3 \
			or translations.interpolation != NifFormat.KeyType.LINEARKEY:
		raise RuntimeError(f"{path.name} has invalid Bip01 translation keys")
	root_keys = translations.keys
	pose_stop = sequence.stop_time - ROOT_HOLD_SECONDS
	expected = (
		(0.0, (0.0, 0.0, 0.0)),
		(pose_stop, (0.0, root_motion, 0.0)),
		(sequence.stop_time, (0.0, root_motion, 0.0)),
	)
	for key, (expected_time, expected_value) in zip(root_keys, expected):
		actual_value = (key.value.x, key.value.y, key.value.z)
		if not close(key.time, expected_time) or any(not close(actual, wanted)
				for actual, wanted in zip(actual_value, expected_value)):
			raise RuntimeError(f"{path.name} has the wrong Bip01 root-motion curve")
	report["pose_duration_seconds"] = pose_stop
	report["root_motion_distance_units"] = root_motion
	report["root_motion_speed_units_per_second"] = root_motion / pose_stop
	return report


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--source-root", type=Path, default=DEFAULT_SOURCE_ROOT)
	parser.add_argument("--output-root", type=Path)
	parser.add_argument("--validate-only", action="store_true")
	args = parser.parse_args()
	source_root = args.source_root.resolve()
	output_root = (args.output_root or source_root / "creature").resolve()
	for filename in ("skeleton.nif", "horse.nif", "validation_report.json") + tuple(
		animation for animation, _, _, _, _, _ in ANIMATIONS):
		if not (source_root / filename).is_file():
			raise FileNotFoundError(source_root / filename)
	motions = {
		"walk": locomotion_root_motion(
			source_root / "build_report.json", "walk", "H_Walk.FBX"),
		"backward": locomotion_root_motion(
			source_root / "build_report.json", "walk_back", "H_Walk_Back.FBX"),
		"trot": locomotion_root_motion(
			source_root / "build_report.json", "trot", "H_Trot.FBX"),
	}
	for clip_name, source_name, loop, vertical in (
			("walk_left", "H_Walk_Left_IP.FBX", True, False),
			("walk_right", "H_Walk_Right_IP.FBX", True, False),
			("trot_left", "H_Trot_Left_IP.FBX", True, False),
			("trot_right", "H_Trot_Right_IP.FBX", True, False),
			("sprint", "H_Sprint_IP.FBX", True, False),
			("sprint_left", "H_Sprint_Left_IP.FBX", True, False),
			("sprint_right", "H_Sprint_Right_IP.FBX", True, False),
			("jump_forward", "H_Jump_Forward.FBX", False, True),
			("jump_canter", "H_Jump_Canter.FBX", False, True),
			("canter", "H_Canter.FBX", True, False),
			("canter_left", "H_Canter_Left_IP.FBX", True, False),
			("canter_right", "H_Canter_Right_IP.FBX", True, False),
		("turn_left", "H_Turn_Left.FBX", True, False),
		("turn_right", "H_Turn_Right.FBX", True, False),
		("neigh", "H_Neigh.FBX", False, False),
		("idle_head_shake", "H_Idle_02_HeadShake.FBX", False, False),
		("idle_look", "H_Idle_03_Look.FBX", False, False),
		("idle_look_opp", "H_Idle_03_Look_Opp.FBX", False, False),
		("idle_step", "H_Idle_04_Step.FBX", False, False)):
		validate_stripped_clip(source_root / "build_report.json", clip_name,
			source_name, loop, vertical)

	if not args.validate_only:
		build_skeleton(source_root / "skeleton.nif", output_root / "skeleton.nif")
	skeleton_root, skeleton_names, collision = validate_skeleton(
		output_root / "skeleton.nif")
	_scale, rotation, translation = skeleton_names[b"Bip01"].get_transform(
		).get_scale_quat_translation()
	if any(not close(getattr(translation, axis), 0.0) for axis in "xyz"):
		raise RuntimeError("Bip01 bind translation changed")
	forward_transform = creature_forward_transform()
	if not args.validate_only:
		build_body(source_root / "horse.nif", output_root / "horse.nif",
			forward_transform)
	bip_rotation = (rotation.w, rotation.x, rotation.y, rotation.z)
	_scale, wrapper, _translation = skeleton_names[b"Bip01 NonAccum"].get_transform(
		).get_scale_quat_translation()
	non_accum_rotation = (wrapper.w, wrapper.x, wrapper.y, wrapper.z)
	if not args.validate_only:
		for source_name, output_name, sequence_name, priority, motion_name, loop in ANIMATIONS:
			motion = motions.get(motion_name)
			build_animation(source_root / source_name, output_root / output_name,
				sequence_name, priority,
				motion["distance_units"] if motion else 0.0, bip_rotation, loop,
				text_keys_for(output_name),
				non_accum_rotation)

	shape_count, body_parts, body_bounds = validate_body(
		output_root / "horse.nif", skeleton_root, skeleton_names)
	collision_fit = validate_capsule_coverage(
		source_root / "horse.nif", source_root / "skeleton.nif")
	animations = []
	for _, output_name, sequence_name, priority, motion_name, loop in ANIMATIONS:
		motion = motions.get(motion_name)
		animation = validate_animation(output_root / output_name,
			sequence_name, priority, skeleton_names,
			motion["distance_units"] if motion else 0.0, bip_rotation, loop,
			text_keys_for(output_name),
			non_accum_rotation)
		animation.update({
			"file": output_name,
			"group": sequence_name.decode("ascii"),
		})
		animations.append(animation)
	report = {
		"passed": True,
		"bounds": rotated_bounds(source_root / "validation_report.json"),
		"shapes": shape_count,
		"body_parts": body_parts,
		"body_bounds": body_bounds,
		"skeleton_nodes": len(skeleton_names),
		"forward_axis": "+Y",
		"forward_axis_bone": "Bip01 Spine0",
		"bip01_rotation": list(bip_rotation),
		"non_accum_rotation": list(non_accum_rotation),
		"locomotion_root_motion": motions,
		"collision": collision,
		"collision_fit": collision_fit,
		"animations": animations,
	}
	report_path = output_root / "creature_test_report.json"
	report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
	verb = "validated" if args.validate_only else "wrote"
	print(f"{verb} {output_root / 'skeleton.nif'}: "
		f"{len(skeleton_names)} nodes, +Y creature forward")
	for animation in animations:
		print(f"{verb} {output_root / animation['file']}: "
			f"{animation['group']}, {animation['duration_seconds']:.3f}s")
	print(f"wrote {report_path}")


if __name__ == "__main__":
	main()
