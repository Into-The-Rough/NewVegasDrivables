#!/usr/bin/env bash
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
recovery_test_dir=$(mktemp -d)
trap 'rm -rf "$recovery_test_dir"' EXIT
cd "$project_dir"
compiler=${CXX:-g++}
#hkresolvebody writes both outputs unconditionally, even when only the body is needed
if rg -n 'HkResolveBody\([^;]*(nullptr|NULL)[^;]*\)' drivables/VehicleRecovery.cpp drivables/StuckRecovery.cpp; then
    echo 'recovery violates the body resolver output-pointer contract' >&2
    exit 1
fi
awk '/^\tvoid FixedCollector::Classify\(/ { capture = 1; print "namespace FlightQuery {" }
     capture && /^\tbool Init\(/ { print "}"; exit }
     capture { print }' drivables/FlightQuery.cpp > "$recovery_test_dir/RecoveryCollector.inc"
awk '/^\tstatic bool ValidCastRotation\(/ { capture = 1; print "namespace FlightQuery {" }
     capture && /^\tbool Execute\(/ { print "}"; exit }
     capture { print }' drivables/FlightQuery.cpp > "$recovery_test_dir/RecoveryRotation.inc"
sed -n '/^enum CollisionLayerTypes/,/^};/p' internal/havok.h > "$recovery_test_dir/RecoveryLayers.inc"
awk '/^NiVector3 Drivables::SceneWorldAngles\(/ { capture = 1 }
     capture { print }
     capture && /^}/ { exit }' internal/scene_math.cpp > "$recovery_test_dir/RecoveryAngles.inc"
for extracted in "$recovery_test_dir"/*.inc; do
    [ -s "$extracted" ] || { echo "nothing extracted for $(basename "$extracted")" >&2; exit 1; }
done
for harness in Recovery RecoveryPolicy RecoveryQuery RecoveryPlacement; do
    "$compiler" -std=c++17 -O2 -Wall -Wextra -Werror -I "$recovery_test_dir" \
        "tests/${harness}Harness.cpp" -o "$recovery_test_dir/$harness"
    "$recovery_test_dir/$harness"
    "$compiler" -std=c++17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer \
        -I "$recovery_test_dir" "tests/${harness}Harness.cpp" -o "$recovery_test_dir/${harness}Sanitized"
    "$recovery_test_dir/${harness}Sanitized"
done

python3 tests/MountRightingHeightHarness.py
python3 tests/RecoverySurfaceHarness.py
python3 tests/RecoveryPlannerHarness.py
python3 tests/StuckRecoveryPolicyHarness.py
