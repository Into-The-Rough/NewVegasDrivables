#!/usr/bin/env bash
set -euo pipefail
cd /mnt/d/plugins/DrivablesNVSE
rest_test_dir=$(mktemp -d /tmp/drivables-rest-tests.XXXXXX)
sed -n '/^\t\tstatic bool RayGroundZ(/,/^\t\t}/p' drivables/OneBody.cpp > "$rest_test_dir/ParkedGroundImplementation.inc"
sed -n '/^\t\tstruct HullState$/,/^\t\t};/p' drivables/OneBody.cpp > "$rest_test_dir/OneBodyHullState.inc"
sed -n '/^\t\tstatic bool AdoptHull(/,/^\t\t}/p' drivables/OneBody.cpp > "$rest_test_dir/OneBodyAdoptImplementation.inc"
sed -n '/^\t\tbool EnsureHull(/,/^\t\t}/p' drivables/OneBody.cpp > "$rest_test_dir/OneBodyEnsureImplementation.inc"
sed -n '/^\s*if (widthGuardProfile \&\& (HkActive()/,/visualGroundLift = 0;/p' drivables/WheelClearance.cpp > "$rest_test_dir/FirstFrameClearanceImplementation.inc"
sed -n '/^\t\tstatic float ProfileHealth(/,/^\t\t}/p' drivables/OneBody.cpp > "$rest_test_dir/OneBodyHealthImplementation.inc"
for extracted in "$rest_test_dir"/*.inc; do
  [ -s "$extracted" ] || { echo "nothing extracted for $(basename "$extracted")" >&2; exit 1; }
done
for suite in RestingSuspension ParkedGroundAdapter OneBodyLifecycle OneBodyPolicy FirstFrameClearance; do
  for mode in optimized sanitized; do
    flags=(-O2)
    if [ "$mode" = sanitized ]; then flags=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie); fi
    g++ -std=c++17 -Wall -Wextra -Wno-multichar "${flags[@]}" -I"$rest_test_dir" "tests/${suite}Harness.cpp" -o "$rest_test_dir/$suite-$mode"
    "$rest_test_dir/$suite-$mode" > "$rest_test_dir/$suite-$mode.log"
    echo "$suite $mode passed"
  done
done
#restingvehicleadapter is composed and compiled by its maintained adapter harness
python3 tests/MountSuspensionAdaptersHarness.py > "$rest_test_dir/RestingVehicleAdapter.log"
echo "RestingVehicleAdapter passed"
echo "Results: $rest_test_dir"
