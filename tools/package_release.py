#!/usr/bin/env python3
"""Build the release zip from tracked files and a production build.

usage: python3 tools/package_release.py [--label NAME] [--out DIR] [--no-build] [--plan]

One zip whose root is the game's Data folder, with a manifest and a sha1 of its contents beside it.
"""
import argparse
import configparser
import hashlib
import re
import subprocess
import sys
import time
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MSBUILD = "/mnt/c/Program Files/Microsoft Visual Studio/2022/Community/MSBuild/Current/Bin/MSBuild.exe"
DEVELOPER_SUFFIXES = (".json", ".orig", ".bak", ".tmp", ".log", ".py", ".csv", ".blend", ".psd")
DEVELOPER_NAMES = ("deploy-exclude.txt",)
INTERNAL_NOTES = ("local test only", "development only")
SOURCE_NOTES = {
    "assets/source/rusty-bicycle/LICENSE.md": "Rusty Bicycle",
    "assets/source/hotrod-replacement/LICENSE.md": "Hotrod Texture Baked",
    "assets/source/apocalyptic-off-road-buggy/LICENSE.md": "Apocalyptic Off Road Buggy",
    "assets/source/buggy-type-736/LICENSE.md": "Buggy Type 736",
    "assets/source/corvega/LICENSE.md": "Fallout - Corvega Atomic V8",
    "assets/source/hoverbike/LICENSE.md": "HoverBikeTVS",
    "assets/source/pershing/LICENSE.md": "M26 Pershing",
    "assets/source/wooden-cart/LICENSE.md": "Wooden Cart",
    "assets/source/classic-wheel/LICENSE.md": "Classic Wheel",
    "assets/source/wheel-lowpoly/LICENSE.md": "Wheel Lowpoly",
}
BICYCLE = "assets/game/rusty-bicycle/"
KITS = "config/NewVegasDrivablesKits.ini"
RAIL_FILES = (
    "config/drivables/rails/WastelandNV_trains.ini",
    "config/drivables/rails/WastelandNV_rail_graph.txt",
    *(f"meshes/drivables/train/{name}.nif" for name in ("boxcar", "flatbed", "handcar", "locomotive")),
    *(f"sound/fx/drivables/train/{name}.wav" for name in (
        "airbrake_hiss_loop", "airhorn_rs3l", "diesel_idle_loop", "handcar_clack", "rail_clack_loop", "station_bell")),
    *(f"textures/drivables/train/streamliner/{name}{suffix}.dds" for suffix in ("", "_n") for name in (
        "flatbed_oak", "flatbed_steel", "streamliner_carpet", "streamliner_ext", "streamliner_int", "streamliner_leather")),
)
REQUIRED = (
    KITS,
    "New Vegas Drivables.esm",
    "config/NewVegasDrivables.ini",
    "config/NewVegasDrivablesAudio.ini",
    "config/NewVegasDrivablesImpacts.ini",
    "config/DrivablesPathing.ini",
    "config/DrivablesTraffic.ini",
    "config/DrivablesDriveBy.ini",
    "meshes/drivables/bicycle/skeleton.nif",
)
#settings only a developer build acts on, with the source file that gates each
DEVELOPER_KEYS = {
    "bHeapWatch": "drivables/HeapWatch.cpp",
    "iHeapWatchBlocks": "drivables/HeapWatch.cpp",
    "bViewAudit": "drivables/ViewAudit.cpp",
    "bViewAuditQuit": "drivables/ViewAudit.cpp",
    "sViewAuditOnly": "drivables/ViewAudit.cpp",
    "bSupportDiagnostics": "drivables/SupportDiagnostics.cpp",
    "bRefQuarantine": "drivables/RefDeleteWatch.cpp",
    "bPackageLoadWatch": "drivables/PackageLoadWatch.cpp",
    "bDynamicsTrace": "drivables/DynamicsDiagnostics.cpp",
    "fDynamicsTraceHz": "drivables/DynamicsDiagnostics.cpp",
}
#settings every build reads whose compiled default is the shipped value, only for testing
DEBUG_KEYS = {
    "config/NewVegasDrivables.ini": ("iCarCrushDebugNudge", "iTrailerLog", "sAiTestRoute", "fBrakeGlowPreview"),
    "config/DrivablesTraffic.ini": ("bDebugSpawners", "bDebugCensus"),
}
PRIVATE_TEXT = re.compile(r"[A-Za-z]:\\Users\\|[A-Za-z]:\\plugins|[A-Za-z]:\\Modding|/mnt/[a-z]/|/home/", re.I)


def tracked(*paths):
    out = subprocess.run(["git", "ls-files", "-z", "--", *paths], cwd=ROOT, capture_output=True, check=True).stdout
    return [name for name in out.decode().split("\0") if name]


def package_path(source):
    if source == "dist/New Vegas Drivables.esm":
        return "New Vegas Drivables.esm"
    if source in SOURCE_NOTES:
        return "docs/licenses/%s.txt" % SOURCE_NOTES[source]
    if source.startswith(BICYCLE):
        inner = source[len(BICYCLE):]
        return inner if inner.split("/")[0] in ("meshes", "textures") else None
    if source.startswith("mod/docs/licenses/"):
        name = source[len("mod/"):]
        if any(mark in name.lower() for mark in INTERNAL_NOTES):
            return None
        return name[:-3] + ".txt" if name.endswith(".md") else name
    if source.startswith("mod/"):
        return source[len("mod/"):]
    if source.startswith("config/"):
        return source
    return None


def strip_keys(data, keys):
    """the ini without these settings, the comment lines directly above each and a section they leave empty"""
    blocks = [[]]
    for line in data.decode("utf-8").split("\n"):
        if line.startswith("["):
            blocks.append([])
        blocks[-1].append(line)
    out = []
    for block in blocks:
        kept, stripped = [], False
        for line in block:
            if line.split("=", 1)[0] in keys and "=" in line:
                while kept and kept[-1].startswith(";"):
                    kept.pop()
                stripped = True
                continue
            kept.append(line)
        if stripped and kept[:1] and kept[0].startswith("[") and not any("=" in l and not l.startswith(";") for l in kept):
            continue
        out += kept
    return "\n".join(out).encode("utf-8")


def plain_note(data):
    """a markdown licence note as plain text: links as text and address, no headings, emphasis or code marks"""
    text = data.decode("utf-8")
    text = re.sub(r"\[([^\]]+)\]\(([^)]+)\)", lambda m: m.group(1) if m.group(1) == m.group(2) else "%s (%s)" % (m.group(1), m.group(2)), text)
    text = re.sub(r"<(https?://[^>]+)>", r"\1", text)
    text = re.sub(r"^#+\s*", "", text, flags=re.M)
    text = re.sub(r"\*\*([^*]+)\*\*", r"\1", text)
    text = re.sub(r"`([^`]+)`", r"\1", text)
    return text.encode("utf-8")


TRANSFORMS = {
    "config/NewVegasDrivables.ini": lambda data: strip_keys(data, set(DEVELOPER_KEYS) | set(DEBUG_KEYS["config/NewVegasDrivables.ini"])),
    "config/DrivablesTraffic.ini": lambda data: strip_keys(data, set(DEBUG_KEYS["config/DrivablesTraffic.ini"])),
}


def developer_file(path):
    name = path.rsplit("/", 1)[-1].lower()
    return name.endswith(DEVELOPER_SUFFIXES) or name in DEVELOPER_NAMES


def plan():
    """package path -> source path under the repo, and the problems that must stop a release"""
    files = {}
    problems = []
    #the post-build copies the bicycle folder first and the mod folder over it
    sources = tracked("mod", "config", "dist/New Vegas Drivables.esm", *SOURCE_NOTES) + tracked(BICYCLE)
    #the development tree can carry these approved assets before the source copy
    path = "mod/" + KITS
    if path not in sources and (ROOT / path).is_file():
        sources.append(path)
    for source in sources:
        target = package_path(source)
        if not target or developer_file(target) or target.startswith("NVSE/"):
            continue
        if target in RAIL_FILES or "/drivables/train/" in target.lower() or "/drivables/rails/" in target.lower():
            continue
        if target.lower().endswith(".md"):
            problems.append("markdown file would ship: " + source)
            continue
        key = target.lower()
        if key in files:
            if not source.startswith(BICYCLE):
                problems.append("two sources for %s: %s and %s" % (target, files[key][1], source))
            continue
        if not (ROOT / source).is_file():
            problems.append("tracked file missing on disk: " + source)
            continue
        files[key] = (target, source)
    staged = {target: source for target, source in files.values()}
    for needed in REQUIRED:
        if needed not in staged:
            problems.append("required file missing: " + needed)
    if KITS in staged:
        catalogue = configparser.ConfigParser(interpolation=None)
        try:
            catalogue.read(ROOT / staged[KITS], encoding="utf-8-sig")
            if not catalogue.sections():
                problems.append("empty kit catalogue")
            for section in catalogue.sections():
                row = catalogue[section]
                for part in row["sParts"].split(","):
                    model = f"meshes/drivables/kits/{row['sKit']}/{part.strip()}.nif"
                    if model.lower() not in files:
                        problems.append(f"{section} missing kit model {model}")
        except (configparser.Error, KeyError, UnicodeError) as error:
            problems.append(f"invalid kit catalogue {error}")
    for target, source in staged.items():
        if target.startswith("docs/licenses/"):
            text = (ROOT / source).read_text(encoding="utf-8", errors="replace")
            if PRIVATE_TEXT.search(text):
                problems.append("note carries a local path: " + source)
    return staged, problems


def build(out):
    build_dir = out / "build"
    build_dir.mkdir(parents=True, exist_ok=True)

    def windows(path):
        return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip() + "\\"

    command = [MSBUILD, subprocess.check_output(["wslpath", "-w", str(ROOT / "DrivablesNVSE.vcxproj")], text=True).strip(),
               "-p:Configuration=Release", "-p:Platform=Win32", "-p:DrivablesMode=production",
               "-p:OutDir=" + windows(build_dir / "out"), "-p:IntDir=" + windows(build_dir / "obj"),
               "-verbosity:minimal"]
    subprocess.run(command, cwd=ROOT, check=True, stdin=subprocess.DEVNULL)
    return build_dir / "out" / "NewVegasDrivables.dll", build_dir / "out" / "NewVegasDrivables.pdb"


def write_archive(out, label, entries):
    digest = hashlib.sha1()
    lines = []
    archive = out / ("New Vegas Drivables %s.zip" % label)
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as zipped:
        for target, source in sorted(entries.items()):
            data = Path(source).read_bytes()
            if target in TRANSFORMS:
                data = TRANSFORMS[target](data)
            elif target.startswith("docs/licenses/") and source.endswith(".md"):
                data = plain_note(data)
            zipped.writestr(zipfile.ZipInfo(target, date_time=(2026, 1, 1, 0, 0, 0)), data, zipfile.ZIP_DEFLATED, 6)
            mark = hashlib.sha1(data).hexdigest()
            digest.update(("%s %s\n" % (mark, target)).encode())
            lines.append("%s %10d %s" % (mark, len(data), target))
    (out / "manifest.txt").write_text("\n".join(lines) + "\n")
    (out / "contents.sha1").write_text(digest.hexdigest() + "\n")
    return archive, len(entries), digest.hexdigest()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--label", default=time.strftime("%Y%m%d"))
    parser.add_argument("--out", default=str(ROOT.parent / "_builds" / "DrivablesNVSE-release"))
    parser.add_argument("--no-build", action="store_true", help="reuse the production build already under the output folder")
    parser.add_argument("--plan", action="store_true", help="list what would ship and stop")
    args = parser.parse_args()
    staged, problems = plan()
    if problems:
        print("\n".join(problems))
        sys.exit("release stopped: %d problems" % len(problems))
    if args.plan:
        size = sum((ROOT / source).stat().st_size for source in staged.values())
        print("%d files, %.1f MB before the plugin" % (len(staged), size / 1048576))
        return
    out = Path(args.out) / args.label
    out.mkdir(parents=True, exist_ok=True)
    built = (out / "build" / "out" / "NewVegasDrivables.dll", out / "build" / "out" / "NewVegasDrivables.pdb")
    if not args.no_build:
        built = build(out)
    for path in built:
        if not path.is_file():
            sys.exit("production build output missing: %s" % path)
    entries = {target: str(ROOT / source) for target, source in staged.items()}
    entries["NVSE/Plugins/NewVegasDrivables.dll"] = str(built[0])
    entries["NVSE/Plugins/NewVegasDrivables.pdb"] = str(built[1])
    entries["docs/licenses/New Vegas Drivables.txt"] = str(ROOT / "LICENSE")
    archive, count, mark = write_archive(out, args.label, entries)
    print("%d files, %.1f MB zipped, sha1 %s -> %s" % (count, archive.stat().st_size / 1048576, mark, archive))


if __name__ == "__main__":
    main()
