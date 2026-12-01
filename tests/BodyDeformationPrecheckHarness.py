"""Compare dent publication with native-buffer builds using the current vehicle meshes."""
import io
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile

import numpy as np
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]


def fixtures(folder):
    for header in ("GeneratedBodyDentProfiles.h", "GeneratedPlaneDentProfile.h", "GeneratedB29DentProfile.h"):
        for line in (ROOT / "dynamics" / header).read_text().splitlines():
            match = re.search(r'\{0x[0-9A-Fa-f]+,\s*"([^"]+)"', line)
            if not match:
                continue
            name = match[1]
            model = N.Data()
            model.read(io.BytesIO((ROOT / f"mod/meshes/drivables/{name}/{name}_onebody.nif").read_bytes()))
            shapes = {s.name.decode(): s for s in model.get_global_iterator() if isinstance(s, N.NiTriShape)}
            for index, (part, vertices, triangles) in enumerate(re.findall(r'\{"([^"]+)",\s*(\d+),\s*(\d+)\}', line)):
                shape = shapes[part]
                data = shape.data
                if (data.num_vertices, data.num_triangles) != (int(vertices), int(triangles)):
                    print("existing profile mismatch; checking refusal", name, part, flush=True)
                stem = folder / f"{name}-{index}"
                with stem.with_suffix(".bin").open("wb") as stream:
                    stream.write(struct.pack("<II4f", data.num_vertices, data.num_triangles, *data.center.as_list(), data.radius))
                    for array in (data.vertices, data.normals, data.bitangents, data.tangents):
                        stream.write(np.array([v.as_list() for v in array], dtype="<f4").tobytes())
                    stream.write(np.array(list(data.get_triangles()), dtype="<u2").tobytes())
                matrix = np.array(shape.get_transform(model.roots[0]).as_list())
                scale = float(np.linalg.norm(matrix[0, :3]))
                pose = (*(matrix[:3, :3] / scale).T.flatten(), *matrix[3, :3], scale)
                stem.with_suffix(".pose").write_bytes(struct.pack("<13f", *pose))
            print("fixtures", name, flush=True)


def base_source():
    source = (ROOT / "drivables/BodyDeformation.cpp").read_text()
    source = "\n".join(line for line in source.splitlines() if not line.startswith('#include "') and line != "#include <windows.h>")
    headers = ("dynamics/VehiclePresentation.h", "drivables/BodyDeformation.h", "drivables/BonnetDamage.h", "drivables/HighwaymanFuelCap.h")
    source = "".join(f'#include "{ROOT / path}"\n' for path in headers) + source
    base = (ROOT / "tests/BodyDeformationHarness.cpp").read_text()
    base = base.replace('static unsigned allocations=0,', 'static unsigned totalAllocations=0;\nstatic unsigned allocations=0,')
    base = base.replace('if(p)++allocations;', 'if(p){++allocations;++totalAllocations;}')
    base = base.replace('#include "../dynamics/BumperContact.h"', f'#include "{ROOT / "dynamics/BumperContact.h"}"')
    clock = r'''
#include <chrono>
struct LARGE_INTEGER { long long QuadPart; };
static bool QueryPerformanceFrequency(LARGE_INTEGER* value) { value->QuadPart=1000000000;return true; }
static bool QueryPerformanceCounter(LARGE_INTEGER* value) {
 value->QuadPart=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();return true;
}
'''
    return base.replace('#include "../drivables/BodyDeformation.cpp"', clock + source)


def main():
    with tempfile.TemporaryDirectory(prefix="dent-precheck-") as temporary:
        folder = Path(temporary)
        fixtures(folder)
        (folder / "BodyDeformationHarness.cpp").write_text(base_source())
        for name in ("BodyDeformationPrecheckHarness", "BodyFleetHarness", "HighwaymanFuelCapHarness"):
            source = folder / (name + ".cpp")
            source.write_text((ROOT / "tests" / source.name).read_text())
            for flags, suffix in ((["-O2"], "release"), (["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"], "sanitized")):
                binary = folder / (name + "-" + suffix)
                subprocess.run(["g++", "-std=c++17", *flags, "-I", str(ROOT), str(source), "-o", str(binary)], check=True)
                subprocess.run([str(binary), str(folder)], check=True, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=1"))


if __name__ == "__main__":
    main()
