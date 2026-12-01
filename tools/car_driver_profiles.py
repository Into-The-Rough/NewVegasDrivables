from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]

CAR_DRIVER_PROFILES = {
	"hummer": {
		"base_low": 0x00000CDA,
		"folder": "hummer",
		"body_forward": 0.0,
		"reverse_arm_motion_scale": 0.5,
		"wrist_limit": 25.0,
		"native_thumb_grip": True,
		"seat": (-11.0, 46.265, 126.0),
		"vehicle": ROOT / "mod/meshes/drivables/hummer/hummer_onebody.nif",
		"visible_vehicle_meshes": ("HummerPaint", "HummerDetails"),
		"wheel_component": {
			"object": "HummerPaint", "vertices": 64,
			"minimum": (14.88, 32.72, 171.08),
			"maximum": (28.91, 59.81, 194.89),
		},
		"wheel_grips": {
			"L": (24.4, 59.3, 188.7),
			"R": (24.4, 33.2, 188.7),
		},
		"pedals": {
			"L": (40.0, 53.5, 150.5),
			"R": (40.0, 39.0, 150.5),
		},
	},
	"buggy": {
		"base_low": 0x00000ADB,
		"folder": "buggy",
		"body_forward": 2.0,
		"body_up": -18.0,
		"reverse_arm_motion_scale": 0.5,
		"wrist_limit": 25.0,
		"native_thumb_grip": True,
		"seat": (0.0, 0.0, 22.0),
		"vehicle": ROOT / "mod/meshes/drivables/buggy/buggy.nif",
		"visible_vehicle_meshes": ("BuggyBodyBase", "BuggyBodyFabric"),
		"wheel_component": {
			"object": "BuggyBodyBase", "vertices": 183,
			"minimum": (32.379, -13.456, 53.557),
			"maximum": (45.164, 13.456, 83.153),
		},
		"wheel_grips": {
			"L": (40.945626, 13.265589, 75.770231),
			"R": (40.990213, -13.753592, 75.770231),
		},
		"pedals": {
			"L": (66.701996, 6.288905, 29.309994),
			"R": (63.701996, -6.262904, 29.309994),
		},
	},
	"hotrod": {
		"base_low": 0x00000ADF,
		"folder": "hotrod",
		"body_forward": 0.0,
		"body_up": 2.0,
		"wrist_limit": 25.0,
		"native_thumb_grip": True,
		"seat": (-16.0, 31.8, 28.0),
		"vehicle": ROOT / "mod/meshes/drivables/hotrod/hotrod.nif",
		"visible_vehicle_meshes": ("HotrodSecondary", "HotrodCabinPan"),
		"wheel_component": {
			"object": "HotrodSecondary", "vertices": 184,
			"minimum": (7.311, 19.095, 70.2),
			"maximum": (20.699, 44.496, 86.541),
		},
		"wheel_grips": {
			"L": (17.476391, 42.572126, 83.519579),
			"R": (17.531370, 21.021278, 83.519579),
		},
		"pedals": {
			"L": (41.935501, 37.732037, 39.325497),
			"R": (41.935501, 25.88496, 39.325497),
		},
	},
	"old_rusty_car": {
		"base_low": 0x00000AF3,
		"folder": "old_rusty_car",
		"body_forward": 0.0,
		"native_thumb_grip": True,
		"reverse_arm_motion_scale": 0.5,
		"wrist_limit": 25.0,
		"seat": (-10.0, 29.0, 20.0),
		"vehicle": ROOT / "mod/meshes/drivables/old_rusty_car/old_rusty_car.nif",
		"visible_vehicle_meshes": ("OldRustyCarDetail",),
		"wheel_component": {
			"object": "OldRustyCarDetail", "vertices": 120,
			"minimum": (16.23, 8.753, 68.744),
			"maximum": (39.402, 43.705, 95.877),
		},
		"wheel_grips": {
			"L": (33.413116, 43.868468, 89.001576),
			"R": (33.456028, 8.632681, 89.059452),
		},
		"pedals": {
			"L": (55.746498, 34.392841, 43.265499),
			"R": (55.746498, 18.09116, 43.265499),
		},
	},
	"buggy_736": {
		"base_low": 0x00000AF8,
		"folder": "buggy_736",
		"body_up": -9.0,
		"reverse_arm_motion_scale": 0.5,
		"wrist_limit": 25.0,
		"native_thumb_grip": True,
		"seat": (-16.0, 29.4, 24.0),
		"vehicle": ROOT / "mod/meshes/drivables/buggy_736/buggy_736.nif",
		"visible_vehicle_meshes": (
			"Type73600Interior", "Type73601Interior", "Type73603Chassis"),
		"wheel_component": {
			"object": "Type73600Interior", "vertices": 417,
			"minimum": (26.279, 10.022, 56.343),
			"maximum": (43.38, 42.762, 84.927),
		},
		"wheel_grips": {
			"L": (38.589984, 40.900348, 78.145177),
			"R": (38.586048, 11.880892, 78.145177),
		},
		"pedals": {
			"L": (62.76, 34.04, 31.59),
			"R": (62.76, 18.77, 31.59),
		},
	},
	"corvega": {
		"base_low": 0x00000AFB,
		"folder": "corvega",
		"body_forward": 15.0,
		"reverse_arm_motion_scale": 0.5,
		"wrist_limit": 25.0,
		"native_thumb_grip": True,
		"seat": (-5.0, 38.0, 0.0),
		"vehicle": ROOT / "mod/meshes/drivables/corvega/corvega.nif",
		"visible_vehicle_meshes": (
			"CorvegaSeatFront", "CorvegaDashboard", "CorvegaInstruments", "CorvegaSteering", "CorvegaPedals"),
		"wheel_component": {
			"object": "CorvegaSteering", "vertices": 60,
			"minimum": (42.047, 24.276, 56.445),
			"maximum": (50.306, 51.383, 82.189),
		},
		"wheel_grips": {
			"L": (47.795214, 51.470958, 75.784808),
			"R": (47.811329, 24.275163, 75.781332),
		},
		"pedals": {
			"L": (73.76, 45.64, 26.59),
			"R": (73.76, 30.37, 26.59),
		},
	},
	"truck_flatbed": {
		"base_low": 0x00000AFE,
		"folder": "truck_flatbed",
		"body_forward": 5.0,
		"body_up": 15.0,
		"reverse_arm_motion_scale": 0.5,
		"wrist_limit": 25.0,
		"native_thumb_grip": True,
		"seat": (105.0, 55.0, 115.0),
		"vehicle": ROOT / "mod/meshes/drivables/truck_flatbed/truck_flatbed.nif",
		"visible_vehicle_meshes": (
			"TruckSeatFront", "TruckDashboard", "TruckInstruments", "TruckSteering", "TruckPedals"),
		"wheel_component": {
			"object": "TruckSteering", "vertices": 60,
			"minimum": (147.047, 41.276, 177.445),
			"maximum": (155.306, 68.383, 203.189),
		},
		"wheel_grips": {
			"L": (152.795214, 68.470958, 196.784808),
			"R": (152.811329, 41.275163, 196.781332),
		},
		"pedals": {
			"L": (164.0, 62.64, 144.59),
			"R": (164.0, 47.37, 144.59),
		},
	},
	"truck_army": {
		"base_low": 0x00000CF7,
		"folder": "truck_army",
		"body_forward": 5.0,
		"body_up": 15.0,
		"reverse_arm_motion_scale": 0.5,
		"wrist_limit": 25.0,
		"native_thumb_grip": True,
		"seat": (105.0, 55.0, 115.0),
		"vehicle": ROOT / "mod/meshes/drivables/truck_army/truck_army.nif",
		"visible_vehicle_meshes": (
			"TruckSeatFront", "TruckDashboard", "TruckInstruments", "TruckSteering", "TruckPedals"),
		"wheel_component": {
			"object": "TruckSteering", "vertices": 60,
			"minimum": (147.047, 41.276, 177.445),
			"maximum": (155.306, 68.383, 203.189),
		},
		"wheel_grips": {
			"L": (152.795214, 68.470958, 196.784808),
			"R": (152.811329, 41.275163, 196.781332),
		},
		"pedals": {
			"L": (164.0, 62.64, 144.59),
			"R": (164.0, 47.37, 144.59),
		},
	},
	"truck_fire": {
		"base_low": 0x00000CFC,
		"folder": "truck_fire",
		"body_forward": 5.0,
		"body_up": 15.0,
		"reverse_arm_motion_scale": 0.5,
		"wrist_limit": 25.0,
		"native_thumb_grip": True,
		"seat": (105.0, 55.0, 115.0),
		"vehicle": ROOT / "mod/meshes/drivables/truck_fire/truck_fire.nif",
		"visible_vehicle_meshes": (
			"TruckSeatFront", "TruckDashboard", "TruckInstruments", "TruckSteering", "TruckPedals"),
		"wheel_component": {
			"object": "TruckSteering", "vertices": 60,
			"minimum": (147.047, 41.276, 177.445),
			"maximum": (155.306, 68.383, 203.189),
		},
		"wheel_grips": {
			"L": (152.795214, 68.470958, 196.784808),
			"R": (152.811329, 41.275163, 196.781332),
		},
		"pedals": {
			"L": (164.0, 62.64, 144.59),
			"R": (164.0, 47.37, 144.59),
		},
	},
	"highwayman": {
		"base_low": 0x00000B03,
		"folder": "highwayman",
		"body_forward": -10.0,
		"body_up": -0.5,
		"wrist_limit": 25.0,
		"native_thumb_grip": True,
		"seat": (0.0, 38.0, 10.0),
		"vehicle": ROOT / "mod/meshes/drivables/highwayman/highwayman.nif",
		"visible_vehicle_meshes": (
			"HighwaymanBody1", "HighwaymanBody2", "HighwaymanFloor"),
		"wheel_component": {
			"object": "HighwaymanBody2", "vertices": 60,
			"minimum": (27.047, 24.276, 65.445),
			"maximum": (35.306, 51.383, 91.189),
		},
		"wheel_grips": {
			"L": (32.795214, 51.470958, 84.784808),
			"R": (32.811329, 24.275163, 84.781332),
		},
		"pedals": {
			"L": (56.107002, 44.163879, 39.271999),
			"R": (56.107002, 31.52112, 39.271999),
		},
	},
	"patrol_car": {
		"base_low": 0x00000B10,
		"folder": "patrol_car",
		"body_forward": 17.0,
		"body_up": 3.0,
		"wrist_limit": 25.0,
		"native_thumb_grip": True,
		"seat": (-15.5, 32.0, 20.0),
		"vehicle": ROOT / "mod/meshes/drivables/patrol_car/patrol_car.nif",
		"visible_vehicle_meshes": ("PatrolCarChassis",),
		"wheel_component": {
			"object": "PatrolCarChassis", "vertices": 112,
			"minimum": (37.905, 9.221, 72.697),
			"maximum": (51.693, 45.246, 106.198),
		},
		"wheel_grips": {
			"L": (47.878867, 43.225376, 98.216275),
			"R": (47.842626, 11.232163, 98.216499),
		},
		"pedals": {
			"L": (68.7295, 35.647564, 50.402493),
			"R": (68.7295, 18.845436, 50.402493),
		},
	},
	"death_car": {
		"base_low": 0x00000B17,
		"folder": "death_car",
		"body_forward": 5.0,
		"body_up": -15.0,
		"reverse_arm_motion_scale": 0.3,
		"wrist_limit": 25.0,
		"seat": (-20.0, 29.0, 65.0),
		"vehicle": ROOT / "mod/meshes/drivables/death_car/death_car.nif",
		"visible_vehicle_meshes": (
			"DeathCarChrome", "DeathCarSeatFront", "DeathCarSeatRear"),
		"wheel_component": {
			"object": "DeathCarChrome", "vertices": 112,
			"minimum": (15.438, 9.119, 91.396),
			"maximum": (28.313, 44.458, 124.604),
		},
		"wheel_grips": {
			"L": (24.692524, 42.454023, 116.594408),
			"R": (24.713618, 11.123031, 116.593853),
		},
		"pedals": {
			"L": (49.806, 35.042591, 68.955002),
			"R": (49.806, 18.560411, 68.955002),
		},
	},
	"formula": {
		"base_low": 0x00000BBB,
		"folder": "formula",
		"body_forward": 0.0,
		"body_up": 6.0,
		"reverse_arm_motion_scale": 0.5,
		"wrist_limit": 25.0,
		"native_thumb_grip": True,
		"seat": (-51.1, 0.0, -6.0),
		"vehicle": ROOT / "mod/meshes/drivables/formula/formula.nif",
		"visible_vehicle_meshes": ("FormulaInterior", "FormulaBody"),
		"wheel_component": {
			"object": "FormulaInterior", "vertices": 314,
			"minimum": (-21.967, -18.813, 47.091),
			"maximum": (-7.143, 18.813, 82.344),
		},
		"wheel_grips": {
			"L": (-10.875861, 17.942662, 73.663313),
			"R": (-10.875861, -17.942662, 73.663313),
		},
		"pedals": {
			"L": (16.654000, 6.000000, 27.870000),
			"R": (16.654000, -6.000000, 27.870000),
		},
	},
}

CAR_DRIVER_PROFILES["go_kart"] = {
    "steering_arm_motion_scale": 0.0,
    "torso_pitch": 4.0,
    "square_hips": True,
    "idle_motion_scale": 0.15,
    "base_low": 0x00000D00,
    "folder": "go_kart",
    "body_forward": 0.0,
    "body_up": 0.0,
    "reverse_arm_motion_scale": 0.35,
    "wrist_limit": 25.0,
    "native_thumb_grip": True,
    "seat": (-13.6, 0.0, -20.0),
    "vehicle": ROOT / "mod/meshes/drivables/go_kart/go_kart.nif",
    "visible_vehicle_meshes": ("KartRubber", "KartPaint", "KartFrame"),
    "wheel_component": {'object': 'KartRubber', 'vertices': 512, 'minimum': (6.237710708141327, -13.499991416931152, 26.31479097524414), 'maximum': (26.850965171813964, 13.5, 45.42905183950195)},
    "wheel_grips": {"L": (18.0, 16.0, 39.5), "R": (18.0, -16.0, 39.5)},
    "pedals": {"L": (56.0, 16.0, 14.0), "R": (56.0, -16.0, 14.0)},
    "knee_poles": {"L": (16.0, 18.0, 23.0), "R": (16.0, -18.0, 23.0)},
}

CAR_DRIVER_PROFILES["jeep_army"] = {
    "base_low": 0x00000DD0,
    "folder": "jeep_army",
    "body_forward": 0.0,
    "body_up": 0.0,
    "reverse_arm_motion_scale": 0.5,
    "wrist_limit": 25.0,
    "native_thumb_grip": True,
    "seat": (-50.248, 35.962, 34.957),
    "vehicle": ROOT / "assets/work/jeep_army/driver_cockpit.nif",
    "visible_vehicle_meshes": ("JeepArmyBody", "JeepArmySeatFrames", "JeepArmySeatPads", "JeepArmySteering",
        "JeepArmySteeringHub", "JeepArmyPedals", "JeepArmyScreenFrame"),
    "wheel_component": {"object": "JeepArmySteering", "vertices": 159,
        "minimum": (-39.027, 17.661, 83.574), "maximum": (-2.424, 54.263, 120.177)},
    "wheel_grips": {"L": (-16.968, 51.318, 109.918), "R": (-16.968, 20.571, 109.918)},
    "pedals": {"L": (9.553, 43.962, 51.388), "R": (9.553, 27.462, 51.388)},
    #a low seat close to the pedals, the knees pass either side of the wheel
    "knee_poles": {"L": (-8.7, 55.0, 95.8), "R": (-8.7, 17.0, 95.8)},
}

FLEET_PROFILE_NAMES = tuple(CAR_DRIVER_PROFILES)
