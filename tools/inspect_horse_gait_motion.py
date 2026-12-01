"""read-only loop-motion measurements for the shipped fast rider gaits."""
import hashlib
import json
from pathlib import Path

from validate_hap_rider_kf import load_nif

ROOT = Path(__file__).resolve().parents[1]
PACK = ROOT / "mod/meshes/characters/_male/idleanims/drivables/horse_pack"


def motion(times, heights):
    incoming = (heights[-1] - heights[-2]) / (times[-1] - times[-2])
    outgoing = (heights[1] - heights[0]) / (times[1] - times[0])
    return {"samples": len(times), "height_range": max(heights) - min(heights),
            "endpoint_gap": heights[-1] - heights[0],
            "incoming_vertical_speed": incoming, "outgoing_vertical_speed": outgoing,
            "vertical_speed_change_at_join": outgoing - incoming}


def inspect(gait):
    path = PACK / f"SpecialIdle_DrvHorse_Rider_{gait}.kf"
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    sequence = load_nif(path).roots[0]
    result = {"gait": gait, "sha256": digest, "seconds": sequence.stop_time, "tracks": {}}
    for block in sequence.controlled_blocks:
        if block.get_node_name() not in (b"Bip01 Pelvis", b"Bip01 Spine"):
            continue
        group = block.interpolator.data.translations
        result["tracks"][block.get_node_name().decode()] = {
            "interpolation": int(group.interpolation),
            **motion([key.time for key in group.keys], [key.value.z for key in group.keys])}
    #only use existing composite measurements when their input matches the current asset
    directory = gait.replace("Left", "_left").replace("Right", "_right").lower()
    for work in ("horse-bounce-polish", "horse-gallop-smoothing", "horse-riding-polish", "horse-steady-legs", "horse-gait-seat"):
        report = ROOT / "build" / work / directory / "contact/contact-report.json"
        if not report.is_file():
            continue
        data = json.loads(report.read_text())
        if data.get("rider_sha256") != digest:
            continue
        rows = data["samples"]
        result["composite"] = {"evidence": str(report.relative_to(ROOT)),
            **motion([row["seconds"] for row in rows],
                     [row["points"]["Bip01 Pelvis"][2] for row in rows])}
        break
    return result


if __name__ == "__main__":
    print(json.dumps([inspect(gait) for gait in
                     ("Canter", "CanterLeft", "CanterRight", "Gallop", "GallopLeft", "GallopRight", "Sprint")], indent=2))
