#!/usr/bin/env bash
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
contact_test_dir=$(mktemp -d)
trap 'rm -rf "$contact_test_dir"' EXIT
cd "$project_dir"
compiler=${CXX:-g++}
for mode in optimized sanitized; do
    flags=(-O2)
    if [[ $mode == sanitized ]]; then
        flags=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer)
    fi
    "$compiler" -std=c++17 "${flags[@]}" tests/HoverBikeContactHarness.cpp -o "$contact_test_dir/contact-$mode"
    "$contact_test_dir/contact-$mode"
done
"$compiler" -std=c++17 -O2 tests/FlightPlannerHarness.cpp -o "$contact_test_dir/planner"
"$contact_test_dir/planner"
python3 tests/FlightActorImpactHarness.py
python3 tests/HoverBikeDodgeHarness.py
python3 tests/HoverBikeImpactHarness.py
python3 tests/HoverBikeSteeringHarness.py
python3 tests/RaceOpponentHarness.py
