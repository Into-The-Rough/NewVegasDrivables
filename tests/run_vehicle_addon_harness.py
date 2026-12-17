import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description="Build and run the production add-on parser harnesses.")
    parser.add_argument("--compiler", default=os.environ.get("CXX", "cl" if os.name == "nt" else "g++"))
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--only", help="run one named harness")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    harnesses = {
        "VehiclePackLoader": ["drivables/VehiclePackLoader.cpp"],
        "VehicleAddonProfiles": ["drivables/VehicleAddonProfiles.cpp", "drivables/ConfigKeys.cpp"],
        "VehicleSettingsIdentity": ["drivables/VehicleSettingsIdentity.cpp"],
        "VehicleAddonImpact": ["audio/VehicleImpactMixer.cpp", "audio/VehicleImpactProfile.cpp"],
        "VehicleAddonParts": ["drivables/VehicleAddonParts.cpp"],
        "VehicleFeatureDefinitions": ["drivables/VehicleFeatureDefinitions.cpp"],
        "CarAnimAssetStore": [],
        "VehicleAddonRig": [],
        "VehicleAddonRegistry": ["drivables/VehicleAddonRegistry.cpp", "drivables/VehicleAddonProfiles.cpp", "drivables/ConfigKeys.cpp", "drivables/VehiclePackLoader.cpp", "drivables/VehicleFeatureDefinitions.cpp", "drivables/VehicleAddonAudio.cpp", "audio/VehicleAudioProfile.cpp", "audio/VehicleImpactProfile.cpp"],
        **{name: ["drivables/VehicleAddonParts.cpp", "tests/VehicleAddonPartsLegacyFixtures.cpp"] for name in ("BonnetDebris", "Boots", "Bumpers", "RearLights", "BumperContacts", "RoadsideContact")},
    }
    if args.only and args.only not in harnesses:
        parser.error("unknown harness: " + args.only)
    with tempfile.TemporaryDirectory(prefix="drivables-addon-tests-") as temporary:
        for name, sources in harnesses.items():
            if args.only and name != args.only:
                continue
            executable = Path(temporary) / (name + (".exe" if os.name == "nt" else ""))
            source_paths = [str(root / "tests" / (name + "Harness.cpp"))] + [str(root / source) for source in sources]
            if Path(args.compiler).stem.lower() == "cl":
                command = [args.compiler, "/nologo", "/std:c++17", "/EHsc", "/W4", "/O2", "/I" + str(root), "/Fe:" + str(executable)]
                if "drivables/VehicleAddonParts.cpp" in sources:
                    command += ["/DVEHICLE_ADDON_PARTS_LINKED"]
                command += source_paths
            else:
                command = [args.compiler, "-std=c++17", "-Wall", "-Wextra", "-Wno-multichar", "-I", str(root), "-include", str(root / "tests/msvc_compat.h")]
                command += ["-fsanitize=address,undefined", "-g"] if args.sanitize else ["-O2"]
                if "drivables/VehicleAddonParts.cpp" in sources:
                    command += ["-DVEHICLE_ADDON_PARTS_LINKED"]
                command += source_paths + ["-o", str(executable)]
            subprocess.run(command, cwd=temporary, check=True)
            if name == "VehicleAddonRegistry":
                for mode in ("happy", "load_order", "optional", "conflicts", "dependencies", "undeclared", "policy", "reserved", "immutable", "builtin_doors", "builtin_doorless", "builtin_one_door", "instruments"):
                    subprocess.run([str(executable), mode, str(root / "tools/author_kit/examples")], cwd=temporary, check=True)
            else:
                subprocess.run([str(executable)], cwd=temporary, check=True)


if __name__ == "__main__":
    main()
