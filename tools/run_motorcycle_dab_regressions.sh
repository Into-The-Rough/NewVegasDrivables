#!/usr/bin/env bash
set -euo pipefail
cd /mnt/d/plugins/DrivablesNVSE
dir=$(mktemp -d /tmp/drivables-dab-tests.XXXXXX)
for mode in optimized sanitized; do
  flags=(-O2)
  if [ "$mode" = sanitized ]; then flags=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie); fi
  g++ -std=c++17 -Wall -Wextra "${flags[@]}" tests/MotorcycleDabHarness.cpp -o "$dir/dab-$mode"
  "$dir/dab-$mode"
  echo "MotorcycleDab $mode passed"
done
