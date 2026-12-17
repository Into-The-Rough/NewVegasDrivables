#!/usr/bin/env python3
import importlib.util
import json
import math
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("trace", ROOT / "tools/analyse_horse_anim_trace.py")
TRACE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(TRACE)


def row(frame, sample, clock=None):
    result = dict(frame=frame, playing=1, control=1, visual_calls=1, pelvis_valid=1,
                  third_person=1, elapsed_s=frame * .01, update_wall_ms=10, game_dt=.01,
                  speed_units_s=500, grounded=1, airborne=0, takeoff=0, action=0,
                  carries=0, carry_pending=0, carry_before=0, carry_after=0, heading_rad=0)
    for part in ("pelvis", "saddle"):
        for axis in "xyz":
            result[f"{part}_{axis}"] = 0
    for slot in TRACE.SLOTS:
        for key, value in dict(token=123, clip=1, state=1, cycle=0, begin=0, end=1,
                               sample=sample, clock=frame * .01 if clock is None else clock,
                               frequency=1).items():
            result[f"{slot}_{key}"] = value
    result["horse_action_state"] = result["horse_action_token"] = 0
    return result


class Analysis(unittest.TestCase):
    def report(self, rows):
        return TRACE.analyse({}, {1: "gallop"}, rows)

    def test_loop_wrap_and_rewind(self):
        rows = [row(0, .99), row(1, 0), row(2, .01)]
        report = self.report(rows)
        self.assertFalse(report["phase_discontinuity_candidates"])
        rows[2]["rider_sample"] = .51
        report = self.report(rows)
        self.assertEqual(len(report["phase_discontinuity_candidates"]), 1)
        self.assertAlmostEqual(report["phase_discontinuity_candidates"][0]["error_cycles"], .5)

    def test_pause_blend_carry_clip_missing_and_frequency(self):
        exclusions = [("playing", 0), ("visual_calls", 0), ("rider_state", 5),
                      ("rider_cycle", 2), ("carries", 1), ("carry_pending", 1),
                      ("rider_clip", 2), ("rider_token", 999), ("rider_frequency", 2)]
        for field, value in exclusions:
            for index in (0, 1):
                rows = [row(0, 0), row(1, .5)]
                rows[1]["horse_move_sample"] = .01
                rows[index][field] = value
                with self.subTest(field=field, index=index):
                    self.assertFalse(self.report(rows)["phase_discontinuity_candidates"])

    def test_camera_timing_ignores_camera_swap(self):
        rows = [row(i, .01 * i) for i in range(3)]
        for i, sample in enumerate(rows):
            sample.update(loop_interval_ms=14, drivables_ms=2, lanes_ms=1, blockers_ms=.1,
                          camera_calls=1, camera_token=1 if i < 2 else 2, camera_elapsed_s=.015 * i,
                          camera_x=3 * i, camera_y=4 * i, camera_z=0)
            for a in range(3):
                for b in range(3):
                    sample[f"camera_r{a}{b}"] = int(a == b)
        perf = self.report(rows)["pacing"]
        self.assertEqual(len(perf["largest_camera_steps"]), 1)
        step = perf["largest_camera_steps"][0]
        self.assertEqual(step["camera_ms"], 15)
        self.assertEqual(step["camera_units"], 5)
        self.assertEqual(step["camera_degrees"], 0)

    def test_pause_hitch_and_long_clock_gap(self):
        rows = [row(0, 0), row(1, .01), row(2, .5, .5)]
        rows[1]["playing"] = 0
        rows[2]["update_wall_ms"] = 5000
        self.assertIsNone(self.report(rows)["update_wall_ms"]["max"])
        rows[1]["playing"] = 1
        report = self.report(rows)
        self.assertEqual(report["updates_over_50ms"], 1)
        self.assertFalse(report["phase_discontinuity_candidates"])

    def test_rider_relative_to_moving_saddle(self):
        rows = [row(0, 0), row(1, .01)]
        rows[1]["pelvis_x"] = rows[1]["saddle_x"] = 1000
        self.assertEqual(self.report(rows)["pelvis_step_units"]["max"], 0)
        rows[1]["pelvis_z"] = 7
        report = self.report(rows)
        self.assertEqual(report["pelvis_step_units"]["max"], 7)
        self.assertEqual(report["largest_pelvis_steps"][0]["frame"], 1)

    def test_neck_rotation_and_identity(self):
        rows = [row(0, 0), row(1, .01)]
        for index, angle in enumerate((0, math.radians(2))):
            rows[index]["neck3_token"] = 123
            matrix = ((math.cos(angle), -math.sin(angle), 0),
                      (math.sin(angle), math.cos(angle), 0), (0, 0, 1))
            for i in range(3):
                for j in range(3):
                    rows[index][f"neck3_r{i}{j}"] = matrix[i][j]
        report = self.report(rows)
        self.assertAlmostEqual(report["neck_step_degrees"]["Head"]["max"], 2)
        self.assertAlmostEqual(report["largest_neck_steps"][0]["degrees_per_wall_second"], 200)
        for field, value in (("neck3_token", 999), ("playing", 0), ("visual_calls", 0),
                             ("update_wall_ms", 200), ("third_person", 0), ("neck3_r00", float("nan"))):
            changed = [dict(r) for r in rows]
            changed[1][field] = value
            with self.subTest(field=field):
                self.assertFalse(self.report(changed)["largest_neck_steps"])

    def test_rider_source_and_applied_adjustment(self):
        rows = [row(0, 0), row(1, .01)]
        for frame, r in enumerate(rows):
            r.update(inertia_apply=9, sway_result=8, sway_before_valid=1, sway_gain=.5)
            for prefix, degrees in (("rider_before0", frame * 2), ("rider_joint0", frame * 6)):
                angle = math.radians(degrees)
                r[prefix + "_token"] = 456
                matrix = ((math.cos(angle), -math.sin(angle), 0), (math.sin(angle), math.cos(angle), 0), (0, 0, 1))
                for i in range(3):
                    for j in range(3):
                        r[f"{prefix}_r{i}{j}"] = matrix[i][j]
        report = self.report(rows)
        self.assertAlmostEqual(report["largest_rider_joint_steps"][0]["degrees"], 6)
        self.assertAlmostEqual(report["largest_rider_source_steps"][0]["degrees"], 2)
        self.assertAlmostEqual(report["largest_inertia_adjustments"][0]["degrees"], 4)
        rows[1]["inertia_apply"] = 10
        report = self.report(rows)
        self.assertFalse(report["largest_rider_joint_steps"])
        self.assertEqual(report["inertia_apply_results"]["context lost"], 1)


class Recorder(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = tempfile.TemporaryDirectory()
        cls.exe = Path(cls.build.name) / "recorder"
        subprocess.run(["g++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
                        "-I", str(ROOT), str(ROOT / "tests/HorseAnimTraceHarness.cpp"),
                        str(ROOT / "drivables/HorseAnimTrace.cpp"), "-o", str(cls.exe)], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.build.cleanup()

    def run_trace(self, mode):
        with tempfile.TemporaryDirectory() as directory:
            subprocess.run([str(self.exe), mode], cwd=directory, check=True)
            return [TRACE.read_trace(path) for path in sorted(Path(directory).glob("*.csv"))]

    def test_lifecycle_and_csv(self):
        traces = self.run_trace("basic")
        self.assertEqual(len(traces), 3)
        metadata, clips, rows = traces[0]
        self.assertEqual(metadata["horse_anim_trace"], "10")
        self.assertEqual(metadata["horse"], "0000002A")
        self.assertEqual(clips[1], 'rider,"gallop"')
        self.assertEqual(len(rows), 3)
        self.assertEqual(rows[0]["visual_calls"], 2)
        for field, value in {"steering_captured": 1, "command_steer": -.5,
                             "heading_before_rad": 3.125, "heading_after_rad": -3.125,
                             "view_steer": 1, "view_cone_deg": 35, "turn_capacity_deg_s": 60,
                             "motion_active": 1, "motion_gait": 2, "bend": -.25,
                             "bend_velocity": -1.5, "pending_action": 7,
                             "yaw_rate_deg_s": -30}.items():
            self.assertEqual(rows[0][field], value)
        self.assertEqual(rows[1]["steering_captured"], 0)
        self.assertEqual(rows[2]["motion_active"], 0)
        self.assertEqual(rows[0]["carries"], 2)
        self.assertAlmostEqual(rows[0]["carry_before"], .2)
        self.assertAlmostEqual(rows[0]["carry_after"], .7)
        self.assertEqual(rows[0]["rider_token"], 1234)
        self.assertEqual(rows[0]["rider_last_time"], .125)
        self.assertEqual(rows[0]["rider_destination"], .25)
        self.assertEqual(rows[0]["rider_blend_end"], 3.5)
        self.assertEqual(rows[0]["rider_partner"], 5678)
        self.assertEqual(rows[0]["life_waiting_for_pivot"], 1)
        self.assertEqual(rows[0]["head_blend_token"], 2222)
        self.assertEqual(rows[0]["head_blend_count"], 7)
        self.assertEqual(rows[0]["head_blend_captured"], 6)
        self.assertEqual(rows[0]["head_look_active"], 1)
        self.assertEqual(rows[0]["head_blend5_token"], 3333)
        self.assertEqual(rows[0]["head_blend5_slot"], 9)
        self.assertEqual(rows[0]["head_blend5_owners"], 2)
        self.assertEqual(rows[0]["head_blend5_normalized"], .125)
        self.assertEqual(rows[0]["head_blend5_ease"], .25)
        self.assertEqual(rows[0]["neck3_token"], 9012)
        self.assertEqual(rows[0]["neck3_r00"], 1)
        self.assertEqual(rows[0]["neck3_r11"], 1)
        self.assertEqual(rows[0]["neck3_r22"], 1)
        self.assertEqual(rows[0]["sway_gain"], .25)
        self.assertEqual(rows[0]["rider_joint0_token"], 3456)
        self.assertEqual(rows[0]["rein_r_applied"], 1)
        self.assertEqual(rows[0]["rein_r_guide_z"], 4)
        self.assertEqual(rows[1]["rein_r_applied"], 0)
        reins = TRACE.analyse(metadata, clips, rows)["reins"]
        self.assertEqual(set(reins), {"r"})
        self.assertAlmostEqual(reins["r"]["largest_arches"][0]["arch"], 4)
        self.assertAlmostEqual(reins["r"]["largest_arches"][0]["arch_up"], 4)
        self.assertAlmostEqual(reins["r"]["largest_arches"][0]["along"], .5)
        self.assertAlmostEqual(reins["r"]["largest_arches"][0]["slack"], 2 * math.sqrt(41) - 10)
        self.assertAlmostEqual(reins["r"]["largest_arches"][0]["neck_clearance"], 1)
        self.assertAlmostEqual(rows[0]["rein_r_finger11_z"], 0.589722 * 3, places=5)
        self.assertEqual(rows[0]["rein_r_hand_z"], -2)
        hands = TRACE.analyse(metadata, clips, rows)["rein_hands"]
        self.assertEqual(set(hands["r"]["joints"]), {"finger11", "hand"})
        joint = hands["r"]["joints"]["finger11"]
        self.assertAlmostEqual(joint["off_strap"]["max"], 3, places=3)
        self.assertAlmostEqual(joint["toward_guide"]["max"], 3, places=3)
        self.assertAlmostEqual(joint["along"]["max"], 0, places=3)
        report = TRACE.analyse(metadata, clips, rows)
        self.assertEqual(report["sway_results"], {"applied": 1})
        self.assertEqual(report["largest_inertia_adjustments"][0]["degrees"], 0)
        self.assertEqual(rows[1]["playing"], 0)
        self.assertEqual(rows[1]["carries"], 0)
        self.assertEqual(rows[2]["visual_calls"], 0)
        json.dumps(TRACE.analyse(metadata, clips, rows), allow_nan=False)

    def test_mounted_quickload_restarts_and_separates_intervals(self):
        traces = self.run_trace("reload")
        self.assertEqual([len(rows) for _, _, rows in traces], [1, 2, 1])
        first, second = traces[1][2]
        self.assertEqual(first["frame"], 0)
        self.assertEqual(first["loop_interval_ms"], 0)
        self.assertGreater(first["drivables_ms"], 0)
        self.assertGreater(second["loop_interval_ms"], 0)
        self.assertEqual(first["camera_x"], 11)
        self.assertEqual(first["camera_r11"], 1)
        self.assertEqual(first["camera_flags"], 123)
        self.assertEqual(first["camera_calls"], 1)
        self.assertEqual(second["camera_calls"], 0)
        self.assertEqual(second["lanes_ms"], 0)
        peak = TRACE.analyse(*traces[1])["pacing"]["longest_intervals"][0]
        self.assertEqual(peak["previous_lanes_ms"], 4)
        self.assertEqual(peak["previous_blockers_ms"], 3)

    def test_original_format_still_readable(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "original.csv"
            path.write_text("#horse_anim_trace,1\n#rows,1\nframe,rider_sample\n0,0.25\n")
            metadata, _, rows = TRACE.read_trace(path)
            self.assertEqual(metadata["horse_anim_trace"], "1")
            self.assertEqual(rows[0]["rider_sample"], .25)
            path.write_text("#horse_anim_trace,2\n#rows,1\nframe,rider_sample\n0,0.25\n")
            self.assertEqual(TRACE.read_trace(path)[0]["horse_anim_trace"], "2")
            path.write_text("#horse_anim_trace,3\n#rows,1\nframe,rider_sample\n0,0.25\n")
            self.assertEqual(TRACE.read_trace(path)[0]["horse_anim_trace"], "3")

    def test_capacity(self):
        traces = self.run_trace("capacity")
        self.assertEqual(len(traces), 1)
        metadata, _, rows = traces[0]
        self.assertEqual(len(rows), 32768)
        self.assertEqual(metadata["dropped"], "7")
        self.assertEqual(rows[-1]["frame"], 32767)


if __name__ == "__main__":
    unittest.main()
