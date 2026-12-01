#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
companion_test_dir=$(mktemp -d)
trap 'rm -rf "$companion_test_dir"' EXIT
compiler=${CXX:-g++}
cd "$project_dir"

for mode in release sanitized; do
    flags=(-O2)
    if [[ "$mode" == sanitized ]]; then
        flags=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie)
    fi
    for harness in CompanionMountPolicy FormationFollow LivingMount HorseAction GroundHitSelection; do
        "$compiler" -std=c++17 -Wall -Wextra -Wno-missing-field-initializers "${flags[@]}" \
            "tests/${harness}Harness.cpp" -o "$companion_test_dir/$harness-$mode"
        "$companion_test_dir/$harness-$mode"
    done
done

python3 tests/CompanionMountSceneHarness.py
python3 tests/CompanionMountFollowHarness.py
python3 tests/CompanionMountWiringHarness.py
python3 tests/HorseMountedMovementHarness.py
python3 tests/HorseMountedPhysicsHarness.py
python3 tests/HorseJumpPairHarness.py
python3 tests/HorseRacePaceHarness.py
