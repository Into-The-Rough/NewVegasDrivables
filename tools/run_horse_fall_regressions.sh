#!/usr/bin/env bash
set -euo pipefail

project_dir=$(cd "$(dirname "$0")/.." && pwd)
fall_test_dir=$(mktemp -d)
trap 'rm -rf "$fall_test_dir"' EXIT
compiler=${CXX:-g++}
cd "$project_dir"

for mode in release sanitized; do
    flags=(-O2)
    if [[ "$mode" == sanitized ]]; then
        flags=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie)
    fi
    for harness in HorseFall LivingMount GroundHitSelection; do
        "$compiler" -std=c++17 -Wall -Wextra -Wno-missing-field-initializers "${flags[@]}" \
            -I . "tests/${harness}Harness.cpp" -o "$fall_test_dir/$harness-$mode"
        "$fall_test_dir/$harness-$mode"
    done
done

python3 tests/HorseFallNativeHarness.py
python3 tests/HorseFallPresentationHarness.py
python3 tests/HorseFallForecastHarness.py
python3 tests/HorseAirAnimationHarness.py
python3 tests/HorseMountedMovementHarness.py
python3 tests/HorseMountedPhysicsHarness.py
python3 tests/HorseJumpPairHarness.py
