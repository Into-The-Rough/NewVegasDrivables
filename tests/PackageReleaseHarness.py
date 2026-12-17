"""The release plan ships tracked game files only: no developer files, no markdown, the bicycle and its notes in."""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import package_release as package

staged, problems = package.plan()
assert not problems, problems

for needed in package.REQUIRED:
    assert needed in staged, needed
assert staged["New Vegas Drivables.esm"] == "dist/New Vegas Drivables.esm"

#the bicycle comes from its own folder, and the mod folder wins where both hold a file
assert staged["meshes/drivables/bicycle/skeleton.nif"].startswith(package.BICYCLE)
assert staged["textures/drivables/rusty_bicycle_d.dds"].startswith(package.BICYCLE)
rider = "meshes/characters/_male/idleanims/drivables/SpecialIdle_DrvBicycleRider.kf"
assert staged[rider] == "mod/" + rider

lowered = [target.lower() for target in staged]
assert len(set(lowered)) == len(lowered), "two files differ only by case"
for target in staged:
    name = target.lower()
    assert not name.endswith(package.DEVELOPER_SUFFIXES + (".md", ".zip")), target
    assert not name.startswith("nvse/"), "the plugin comes from the production build, not the tree"
    assert not name.startswith(("textures/effects/", "textures/dlcanch/", "textures/gore/")), target
    assert name.rsplit("/", 1)[-1] not in package.DEVELOPER_NAMES, target
    assert not any(mark in name for mark in package.INTERNAL_NOTES), target

#every licence note ships as text, the six source notes under their deployed names
notes = [target for target in staged if target.startswith("docs/licenses/")]
assert all(not note.endswith(".md") for note in notes)
for name in package.SOURCE_NOTES.values():
    assert "docs/licenses/%s.txt" % name in staged, name
assert "docs/licenses/Skateboard.txt" in staged

#one archive holds everything
assert not hasattr(package, "layer") and hasattr(package, "write_archive")
assert "meshes/drivables/bicycle/skeleton.nif" in staged and "menus/Drivables/HorseCommandWheel.xml" in staged
#the wheel hit-tests through its own radial prefab, the shared one moves its centre per ui mod
wheel_xml = (ROOT / "mod/menus/Drivables/HorseCommandWheel.xml").read_text()
assert "menus/prefabs/horse_button_wheel.xml" in staged and "button_companion_wheel.xml" not in wheel_xml
assert wheel_xml.count('<include src="horse_button_wheel.xml"/>') == 8
assert "meshes/characters/_male/idleanims/drivables/skateboard_pack/Idles/SpecialIdle_DrvSk_Stand_Idle.kf" in staged

#a local path in a note stops the release
assert package.PRIVATE_TEXT.search(r"archive: C:\Users\someone\Downloads\a.zip")
assert package.PRIVATE_TEXT.search("/mnt/d/Modding/x")
assert not package.PRIVATE_TEXT.search(r"Data\Sound\fx\drivables")

#the shipped ini drops the settings only a developer build acts on, each gated in the file named for it
ini = (ROOT / "config/NewVegasDrivables.ini").read_bytes()
shipped = package.TRANSFORMS["config/NewVegasDrivables.ini"](ini).decode()
source_keys = {line.split("=", 1)[0] for line in ini.decode().split("\n") if "=" in line and not line.startswith(";")}
shipped_keys = {line.split("=", 1)[0] for line in shipped.split("\n") if "=" in line and not line.startswith(";")}
stripped = set(package.DEVELOPER_KEYS) | set(package.DEBUG_KEYS["config/NewVegasDrivables.ini"])
assert source_keys - shipped_keys == stripped, source_keys - shipped_keys ^ stripped
for key in ("bFixSavedSearchPackages", "fExtraGravity", "fRoadFollow", "iKeyConfigMenu"):
    assert key in shipped_keys, key
#a section the stripping empties goes, one that only ever held comments stays
assert "[Advanced]" in shipped and "[Pad]" in shipped and "[DynamicsDev]" not in shipped
for key, gate in package.DEVELOPER_KEYS.items():
    text = (ROOT / gate).read_text()
    assert "DRIVABLES_BUILD_MODE" in text or "BuildMode::Developer" in text, (key, gate)
assert "off for normal play" not in shipped, "a stripped setting's comment is still there"

traffic = (ROOT / "config/DrivablesTraffic.ini").read_bytes()
traffic_shipped = package.TRANSFORMS["config/DrivablesTraffic.ini"](traffic).decode()
for key in package.DEBUG_KEYS["config/DrivablesTraffic.ini"]:
    assert key + "=" in traffic.decode() and key + "=" not in traffic_shipped, key
assert "developer/tester only" not in traffic_shipped
print("PASS release plan: %d files in one archive, tracked only, notes as text, developer and debug settings out" % len(staged))
