import hashlib
import pickle
import re
from pathlib import Path


def contribution(cache, kind, name, digest, build):
    """one plugin's parsed share of a load order merge, kept by its name and bytes so an unchanged plugin is never
    parsed again"""
    if cache is None:
        return build()
    tag = hashlib.sha256(f"{kind}|{name.lower()}|{digest}".encode()).hexdigest()
    label = re.sub(r"[^\w.-]", "-", kind)
    path = Path(cache) / "plugins" / f"{label}-{tag}.pickle"
    if path.exists():
        with path.open("rb") as stream:
            return pickle.load(stream)
    result = build()
    path.parent.mkdir(parents=True, exist_ok=True)
    partial = path.with_suffix(".partial")
    with partial.open("wb") as stream:
        pickle.dump(result, stream, protocol=pickle.HIGHEST_PROTOCOL)
    partial.replace(path)
    return result
