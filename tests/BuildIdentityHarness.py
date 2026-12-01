from pathlib import Path
import subprocess
import tempfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
for copy_id in (None, "0123456789abcdef", "fedcba9876543210"):
    with tempfile.TemporaryDirectory(prefix="drivables-identity-") as directory:
        work = Path(directory)
        source = work / "identity.cpp"
        source.write_text('#include "src/BuildIdentity.h"\n'
                          'int main() { Drivables::BuildIdentity::Write(); }\n')
        binary = work / "identity"
        flags = [f"-DDRIVABLES_COPY_ID={copy_id}"] if copy_id else []
        subprocess.run(["g++", "-std=c++17", "-O2", "-DDRIVABLES_BUILD_MODE=2",
                        *flags, "-I", str(ROOT), str(source),
                        str(ROOT / "src/BuildIdentity.cpp"), "-o", str(binary)], check=True)
        ordinary = work / "new_vegas_drivables.log"
        ordinary.write_text("existing diagnostic log\n")
        marker = work / "new_vegas_drivables_build.log"
        subprocess.run([str(binary)], cwd=work, check=True)
        if copy_id:
            assert marker.read_text() == f"New Vegas Drivables build {copy_id}\n"
            assert copy_id.encode() in binary.read_bytes()
            subprocess.run([str(binary)], cwd=work, check=True)
            assert marker.read_text() == f"New Vegas Drivables build {copy_id}\n"
            marker.unlink()
            marker.mkdir()
            subprocess.run([str(binary)], cwd=work, check=True)
            assert marker.is_dir()
        else:
            assert not marker.exists()
        assert ordinary.read_text() == "existing diagnostic log\n"

main = (ROOT / "main.cpp").read_text()
load = main[main.index("bool NVSEPlugin_Load"):]
assert load.count("Drivables::BuildIdentity::Write();") == 1
ns = {"ms": "http://schemas.microsoft.com/developer/msbuild/2003"}
project = ET.parse(ROOT / "DrivablesNVSE.vcxproj")
definitions = [item for item in project.findall(".//ms:ClCompile", ns)
               if item.attrib.get("Include") == "src\\BuildIdentity.cpp"]
assert len(definitions) == 1
assert "DRIVABLES_COPY_ID=$(DrivablesCopyId)" in definitions[0].findtext("ms:PreprocessorDefinitions", namespaces=ns)
print("PASS: marked production writes one local build ID, unmarked builds do no I/O, ordinary logs untouched, failures harmless")
