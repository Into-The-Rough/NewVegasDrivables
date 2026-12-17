"""Build a separate MO2 override from an installed copy of Advanced 3rd Person Camera 2.03."""
import argparse
from pathlib import Path

UDF = Path("nvse/user_defined_functions/A3PC")
RUNNER = Path("nvse/plugins/scripts/gr_A3PC.txt")
RIDING = "Player.IsDriving || Player.IsRiding"
ON_FOOT = "Player.IsDriving == 0 && Player.IsRiding == 0"
WHEEL = "if PC1st == 0 && IsKeyDisabled 264 == 0 && IsKeyDisabled 265 == 0"


def replace(source, old, new, count=1):
    if source.count(old) != count:
        raise ValueError(f"Unexpected A3PC script, expected {count} occurrences of {old!r}")
    return source.replace(old, new)


def patch(folder):
    def read(path):
        return (folder / path).read_text(encoding="ascii")

    if '"*_TFinVehicle"' not in read(RUNNER):
        raise ValueError("Expected A3PC 2.03")

    main = UDF / "Script_A3PC.txt"
    reset = UDF / "Reset.txt"
    idle = UDF / "PlayGroup.txt"
    skip = 'if Player.AuxVarGetFlt "*_TFinVehicle" == 1'
    # reset is also queued for the frame after leaving a vehicle
    return {
        main: replace(read(main), skip, f"{skip} || {RIDING}"),
        reset: replace(read(reset), "if GetVATSMode > 0", f"if GetVATSMode > 0 || {RIDING}"),
        idle: replace(read(idle), WHEEL, f"{WHEEL} && {ON_FOOT}", 4),
    }



if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("mods", type=Path)
    args = parser.parse_args()
    scripts = patch(args.source)
    output = args.mods / "New Vegas Drivables - A3PC 2.03"
    for path, script in scripts.items():
        dest = output / path
        data = script.replace("\n", "\r\n").encode("ascii")
        if dest.exists():
            if dest.read_bytes() != data:
                raise FileExistsError(dest)
            continue
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data)
    print(output)
