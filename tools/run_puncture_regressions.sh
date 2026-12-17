#!/usr/bin/env bash
set -euo pipefail
cd /mnt/d/plugins/DrivablesNVSE
tyre_test_dir=$(mktemp -d /tmp/drivables-puncture-tests.XXXXXX)
sed -n '/^namespace IdleQueue/,$p' drivables/IdleQueue.cpp > "$tyre_test_dir/IdleQueueImplementation.inc"
sed -n '/^namespace IdleCleanup/,$p' drivables/IdleCleanup.h > "$tyre_test_dir/IdleCleanupImplementation.inc"
sed -n '/^\tstatic void EndSeatedRider(/,/^\t}/p; /^\tvoid StopSeatedRider(/,/^\t}/p' drivables/RiderAnim.cpp > "$tyre_test_dir/DriverIdleStopImplementation.inc"
sed -n '/^\tvoid SetSeatedRiderIdleForm(/,/^\t}/p' drivables/RiderAnim.cpp > "$tyre_test_dir/DriverIdleSelectImplementation.inc"
sed -n '/^namespace Drivables::PuncturedTyre/,$p' drivables/PuncturedTyre.cpp > "$tyre_test_dir/PuncturedTyreImplementation.inc"
sed -n '/^\tnamespace PuncturedTyre$/,/^\t}/p' drivables/ParkedTyreContacts.cpp > "$tyre_test_dir/PuncturedTyreParkedImplementation.inc"
sed -n '/^\tstatic void RestoreNodeRest(/,/^\t}/p' Drivables.cpp > "$tyre_test_dir/PuncturedTyreRestoreImplementation.inc"
sed -n '/^\tvoid Bind(State& state, UInt8\* root)/,/^\t}/p; /^\tvoid Restore(State& state, UInt8\* root)/,/^\t}/p' drivables/MountSuspension.cpp > "$tyre_test_dir/MountSuspensionRestoreImplementation.inc"
sed -n '/^\tbool PuncturedTyre::SettleParked(/,/^\t}/p' drivables/ParkedTyreContacts.cpp > "$tyre_test_dir/TruckStanceImplementation.inc"
sed -n '/^\t\t\tCarAnim::Signals sig;/,/^\t\t\tsig.igniting =/p' drivables/RiderAnim.cpp > "$tyre_test_dir/CarAnimSignalsImplementation.inc"
sed -n '/^\tstruct Entry$/,/^\t};/p; /^\tstatic const Entry kEntries\[\]/,/^\t};/p; /^\tstatic const char\* kStateNames\[\]/,/^\t};/p' drivables/CarAnim.cpp > "$tyre_test_dir/CarAnimEntriesImplementation.inc"
sed -n '/^\tnamespace HandoffTrace$/,/^\t}/p' drivables/CarAnim.cpp > "$tyre_test_dir/CarAnimTraceImplementation.inc"
sed -n '/^\tstatic void Play(/,/^\t}/p' drivables/CarAnim.cpp > "$tyre_test_dir/CarAnimPlayImplementation.inc"
sed -n '/^\tstatic void Done(/,/^\t}/p' drivables/CarAnim.cpp > "$tyre_test_dir/CarAnimDoneImplementation.inc"
sed -n '/^\tstatic bool IsOurs(/,/^\t}/p; /^\tstatic bool OwnsOurs(/,/^\t}/p' drivables/CarAnim.cpp > "$tyre_test_dir/CarAnimOwnershipImplementation.inc"
sed -n '/^\tstatic void StopOurs(/,/^\t}/p' drivables/CarAnim.cpp > "$tyre_test_dir/CarAnimStopImplementation.inc"
sed -n '/^\tvoid Suspend(/,/^\t}/p' drivables/CarAnim.cpp > "$tyre_test_dir/CarAnimSuspendImplementation.inc"
sed -n '/^\tvoid End(/,/^\t}/p' drivables/CarAnim.cpp > "$tyre_test_dir/CarAnimEndImplementation.inc"
sed -n '/^\tvoid Update(Rider\& r, Actor\* actor, const Signals\& in, float dt)/,/^\t}/p' drivables/CarAnim.cpp > "$tyre_test_dir/CarAnimUpdateImplementation.inc"
sed -n '/^\tstatic float RiderGroundZ()/,/^\t}/p' drivables/RiderAnim.cpp > "$tyre_test_dir/RiderGroundImplementation.inc"
sed -n '/^\tstatic void BuildSeatedRiderTarget(/,/^\t}/p' drivables/RiderAnim.cpp > "$tyre_test_dir/DriverGroundTargetImplementation.inc"
sed -n '/^\tstatic bool HkRecoverSunk(/,/^\t}/p' drivables/HavokPhysics.cpp > "$tyre_test_dir/SunkRecoveryImplementation.inc"
sed -n '/^\tstatic bool AssistLandingCurve(/,/^\t}/p; /^\tstatic LandingDamage::Result TrackLandingDamage(/,/^\t}/p' Drivables.cpp > "$tyre_test_dir/TrackLandingDamageImplementation.inc"
sed -n '/^\t\tif ((s_fCollTimer <= 0 .*landingDamage.amount > 0) {$/,/^\t\t}$/p' Drivables.cpp > "$tyre_test_dir/LandingCollisionDamageImplementation.inc"
sed -n '/^\t\tstatic float ProfileHealth(/,/^\t\t}/p; /^\t\tfloat Damage(UInt32 hullRefID, float amount, bool allowFire)/,/^\t\t}/p' drivables/OneBody.cpp > "$tyre_test_dir/LandingHullDamageImplementation.inc"
sed -n '/^\tfloat BlowoutChance(/,/^\t}/p' drivables/Tyres.cpp > "$tyre_test_dir/BlowoutChanceImplementation.inc"
for extracted in "$tyre_test_dir"/*.inc; do
  [ -s "$extracted" ] || { echo "nothing extracted for $(basename "$extracted")" >&2; exit 1; }
done
for symbol in ResetParked ApplyParked UpdateParked; do
  rg -q "void $symbol\(" "$tyre_test_dir/PuncturedTyreParkedImplementation.inc"
done
rg -q 'bool PuncturedTyre::SettleParked\(' "$tyre_test_dir/TruckStanceImplementation.inc"
suites=(TyreDeformation FlatTyre PuncturedTyre PuncturedTyreParked TruckStance TruckStanceAdapter TyreHitSelection TyrePatch DoorAnimation CarTransitionProfile CarTransitionPlayback VehicleCamera CameraTransitionMotion RiderAlignment CarAnimPolicy CarAnimSignals CarAnimHandoff DriverIdleExit GroundEvidence LandingDamage ScaledLandingDamage)
if (( $# )); then suites=("$@"); fi
for suite in "${suites[@]}"; do
  for mode in optimized sanitized; do
    flags=(-O2)
    if [ "$mode" = sanitized ]; then flags=(-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie); fi
    g++ -std=c++17 -Wall -Wextra "${flags[@]}" -I"$tyre_test_dir" "tests/${suite}Harness.cpp" -o "$tyre_test_dir/$suite-$mode"
    "$tyre_test_dir/$suite-$mode" > "$tyre_test_dir/$suite-$mode.log"
    echo "$suite $mode passed"
  done
done
echo "Results: $tyre_test_dir"
