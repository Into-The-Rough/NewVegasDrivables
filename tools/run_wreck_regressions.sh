#!/usr/bin/env bash
set -euo pipefail
cd /mnt/d/plugins/DrivablesNVSE
wreck_test_dir=$(mktemp -d /tmp/drivables-wreck-tests.XXXXXX)
sed -n '/^namespace Drivables::WreckPhysics/,$p' drivables/WreckPhysics.cpp > "$wreck_test_dir/WreckPhysicsImplementation.inc"
for mode in optimized sanitized; do
  flags=(-O2)
  if [ "$mode" = sanitized ]; then flags=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie); fi
  g++ -std=c++17 -Wall -Wextra "${flags[@]}" -I"$wreck_test_dir" tests/WreckPhysicsHarness.cpp -o "$wreck_test_dir/wreck-$mode"
  "$wreck_test_dir/wreck-$mode"
done
echo "Results: $wreck_test_dir"
