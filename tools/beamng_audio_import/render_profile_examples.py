#!/usr/bin/env python3

import argparse
import re
from pathlib import Path

import import_pack


def section(text, identifier):
    start = text.index(f"[AudioProfile.{identifier}]")
    end = text.find("\n[AudioProfile.", start + 1)
    return text[start : end if end >= 0 else None].strip()


def main():
    repo = Path(__file__).resolve().parents[2]
    inventory = repo / "tools" / "beamng_audio_inventory"
    parser = argparse.ArgumentParser(description="Render complete selected Highwayman and buggy profiles into the format specification")
    parser.add_argument("--pack", required=True)
    parser.add_argument("--assignments", default=str(inventory / "vehicle_assignments.json"))
    parser.add_argument("--engine-sets", default=str(inventory / "engine_sets.json"))
    parser.add_argument("--manifest", default=str(inventory / "pack_manifest.json"))
    parser.add_argument("--document", default=str(repo / "docs" / "audio" / "vehicle_audio_profile_spec.md"))
    args = parser.parse_args()
    source = import_pack.Source(args.pack)
    try:
        profiles, _ = import_pack.collect_plan(
            source,
            import_pack.load_json(args.manifest),
            import_pack.load_json(args.engine_sets),
            import_pack.load_json(args.assignments),
            set(),
        )
        ini = import_pack.profile_ini(profiles)
    finally:
        source.close()
    generated = (
        "<!-- BEGIN GENERATED EXAMPLES -->\n\n"
        "### Highwayman\n\n```ini\n"
        + section(ini, "highwayman")
        + "\n```\n\n### Apocalyptic Buggy\n\n```ini\n"
        + section(ini, "apocalyptic_buggy")
        + "\n```\n\n<!-- END GENERATED EXAMPLES -->"
    )
    document = Path(args.document)
    text = document.read_text(encoding="utf-8")
    pattern = re.compile(r"<!-- BEGIN GENERATED EXAMPLES -->.*?<!-- END GENERATED EXAMPLES -->", re.DOTALL)
    updated, count = pattern.subn(generated, text)
    if count != 1:
        raise ValueError(f"expected one generated example block in {document}, found {count}")
    document.write_text(updated, encoding="utf-8")
    print(f"rendered {document}")


if __name__ == "__main__":
    main()
