import hashlib
import os
import struct
import sys
import zlib
from pathlib import Path

from bsa_archive import BSAReader
from road_network.plugin_cache import contribution

#the installed game and profile, read natively on windows or through the wsl mount
kDrive = Path("D:/") if os.name == "nt" else Path("/mnt/d")
kData = kDrive / "SteamLibrary/steamapps/common/Fallout New Vegas/Data"
kProfile = kDrive / "Modding/VNV/profiles/Viva New Vegas Extended"
kCache = Path(os.environ.get("LOCALAPPDATA", "/tmp")) / "drivables-road-network" if os.name == "nt" else Path("/tmp/drivables-road-network")


def identity(plugin, masters, form):
    owners = [*masters, plugin]
    index = form >> 24
    if index >= len(owners):
        raise ValueError(f"{plugin}: invalid master index for {form:08X}")
    return f"{owners[index].lower()}:{form & 0xFFFFFF:06X}"


class Assets:
    def __init__(self, data, profile):
        mods = profile.parent.parent / "mods"
        names = [s[1:] for s in (profile / "modlist.txt").read_text(encoding="utf-8-sig").splitlines()
                 if s.startswith("+")]
        self.roots = [profile.parent.parent / "overwrite", *[mods / s for s in names], data]
        self.directories = {}
        self.archives = []
        self.conflicts = {}
        self.cache = {}

    def case_path(self, root, relative):
        current = root
        for part in relative.replace("\\", "/").split("/"):
            if current not in self.directories:
                self.directories[current] = ({p.name.lower(): p for p in current.iterdir()}
                                             if current.is_dir() else {})
            current = self.directories[current].get(part.lower())
            if current is None:
                return None
        return current if current.is_file() else None

    def loose(self, relative):
        return next((p for root in self.roots if (p := self.case_path(root, relative))), None)

    def index_archives(self, plugin_names, profile):
        #only configured archives and archives associated with active plugins are candidates.
        names = []
        for ini in ("fallout.ini", "FalloutCustom.ini"):
            path = self.case_path(profile, ini)
            if path:
                for line in path.read_text(errors="replace").splitlines():
                    key, _, value = line.partition("=")
                    if key.strip().lower() in ("sarchivelist", "sarchivelist2"):
                        names.extend(s.strip() for s in value.split(",") if s.strip())
        stems = {Path(n).stem.lower() for n in plugin_names}
        for root in self.roots:
            self.case_path(root, "__index__")
            for lower in self.directories.get(root, {}):
                if lower.endswith(".bsa") and any(lower == s + ".bsa" or lower.startswith(s + " - ") for s in stems):
                    names.append(lower)
        for name in dict.fromkeys(n.lower() for n in names):
            path = self.loose(name)
            if path:
                self.archives.append(BSAReader(str(path)))

    def mesh(self, model):
        name = "meshes/" + model.replace("\\", "/")
        key = name.lower()
        if key in self.cache:
            return self.cache[key]
        loose = self.loose(name)
        if loose:
            result = (loose.read_bytes(), str(loose), None)
        else:
            hits = [(a, a.extract(name)) for a in self.archives if a.has_file(name)]
            hashes = {hashlib.sha256(data).hexdigest() for _, data in hits}
            if len(hashes) > 1:
                self.conflicts[key] = [a.filepath for a, _ in hits]
                result = (None, None, "conflicting archives; winning asset needs live VFS confirmation")
            elif hits:
                result = (hits[0][1], hits[0][0].filepath, None)
            else:
                result = (None, None, "mesh not found")
        self.cache[key] = result
        return result


def profile_records(name, path, raw, PluginFile):
    """the plugin's record edits in its own order, resolved against nothing but its own masters"""
    plugin = PluginFile(str(path))
    edits = []

    def key(fid):
        return identity(name, plugin.masters, fid)

    def values(info):
        body = raw[info.offset + 24:info.offset + 24 + info.data_size]
        if info.flags & 0x40000:
            body = zlib.decompress(body[4:])
        return {s.type: s.data for s in plugin._parse_subrecords(body)}

    for wid, children in plugin.worldspace_cells.items():
        for cell in children:
            edits.append(("cell", key(cell), key(wid)))
    ref_cells = {fid: key(cell) for cell, children in plugin.cell_children.items() for fid in children}
    for kind in ("WRLD", "STAT", "MSTT", "ACTI", "SCOL", "REFR"):
        for fid in plugin.type_index[kind]:
            try:
                key(fid)
            except ValueError as exc:
                edits.append(("unresolved", dict(ref=f"{name}:disk-{fid:08X}", reason=str(exc))))
                continue
            info = plugin.records[fid]
            v = values(info)
            record = dict(edid=info.edid or "", flags=info.flags, source=name)
            if kind == "WRLD":
                record["name"] = v.get("FULL", b"").rstrip(b"\0").decode(errors="replace")
                edits.append(("world", key(fid), record))
            elif kind == "REFR":
                if info.flags & 0x20:
                    edits.append(("ref update", key(fid), record))
                    continue
                if "NAME" in v and len(v.get("DATA", b"")) == 24:
                    try:
                        base = key(struct.unpack("<I", v["NAME"])[0])
                    except ValueError as exc:
                        edits.append(("ref unresolved", key(fid), dict(ref=key(fid), reason=str(exc))))
                        continue
                    record.update(base=base,
                                  pose=struct.unpack("<6f", v["DATA"]),
                                  scale=struct.unpack("<f", v.get("XSCL", struct.pack("<f", 1)))[0],
                                  conditional="XESP" in v)
                    if "XMRK" in v:
                        #map marker: its name and type choose journey destinations
                        record["marker"] = dict(name=v.get("FULL", b"").rstrip(b"\0").decode(errors="replace"),
                                                type=v["TNAM"][0] if len(v.get("TNAM", b"")) else 0)
                    edits.append(("ref", key(fid), record, ref_cells.get(fid)))
                else:
                    edits.append(("ref update", key(fid), record))
            elif "MODL" in v:
                record["model"] = v["MODL"].rstrip(b"\0").decode(errors="replace")
                edits.append(("base", key(fid), record))
            else:
                edits.append(("base update", key(fid), record))
    return edits


def read_profile(data, profile, espfmt, cache=None):
    sys.path.insert(0, str(espfmt))
    from espfmt.parser import PluginFile

    names = [s.strip().lstrip("*") for s in (profile / "plugins.txt").read_text(encoding="utf-8-sig").splitlines()
             if s.strip() and not s.startswith("#")]
    assets = Assets(data, profile)
    assets.index_archives(names, profile)
    bases, refs, worlds, cells, inputs, unresolved = {}, {}, {}, {}, [], []
    for name in names:
        path = assets.loose(name)
        if not path:
            raise FileNotFoundError(f"Active plugin missing: {name}")
        raw = path.read_bytes()
        digest = hashlib.sha256(raw).hexdigest()
        inputs.append(dict(name=name, path=str(path), sha256=digest))
        edits = contribution(cache, "profile-v1", name, digest, lambda: profile_records(name, path, raw, PluginFile))
        for edit in edits:
            kind, target = edit[0], edit[1]
            if kind == "cell":
                cells[target] = edit[2]
            elif kind == "unresolved":
                unresolved.append(target)
            elif kind == "world":
                worlds[target] = edit[2]
            elif kind == "ref":
                record = dict(edit[2], cell=edit[3] if edit[3] is not None else refs.get(target, {}).get("cell"))
                refs[target] = record
            elif kind == "ref update":
                if target in refs:
                    refs[target].update(edit[2])
            elif kind == "ref unresolved":
                unresolved.append(edit[2])
                refs.pop(target, None)
            elif kind == "base":
                bases[target] = edit[2]
            elif kind == "base update":
                if target in bases:
                    bases[target].update(edit[2])
        print(f"merged {name}", flush=True)
    exterior = {key: dict(ref, world=cells[ref["cell"]]) for key, ref in refs.items() if ref.get("cell") in cells}
    return dict(bases=bases, refs=exterior, worlds=worlds, inputs=inputs, unresolved_records=unresolved), assets
