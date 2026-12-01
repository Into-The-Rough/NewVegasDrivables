"""Rotate new_vegas_drivables.log natively on a Windows volume with every slot full, while WSL readers hold slots open."""
from pathlib import Path
import shutil
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
SLOTS = 32
main = (ROOT / "main.cpp").read_text()
rotation = main[main.index("constexpr unsigned kPreviousLogs"):main.index("void Log(const char* fmt")]
loading = main[main.index("bool NVSEPlugin_Load"):main.index("g_pluginHandle = nvse->GetPluginHandle();")]
assert "__DATE__" not in loading and "__TIME__" not in loading, "the rotation line must not carry a stamp from a translation unit that may not recompile"
assert "LinkStamp(linked);" in loading and "(error %lu)" in loading and "rotation.step" in loading

work = ROOT / "build/log_rotation"
shutil.rmtree(work, ignore_errors=True)
logs = work / "logs"
logs.mkdir(parents=True)


def windows(path):
    return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()


(work / "rotate.cpp").write_text(r'''
#include <windows.h>
#include <cstdio>
#include <cstring>
''' + rotation + r'''
int main(int argc, char** argv)
{
	if (!SetCurrentDirectoryA(argv[1])) return 3;
	if (argc > 2 && !strcmp(argv[2], "replace")) {
		BOOL moved = MoveFileExA(argv[3], argv[4], MOVEFILE_REPLACE_EXISTING);
		printf("%d %lu\n", moved ? 1 : 0, moved ? 0ul : GetLastError());
		return 0;
	}
	HANDLE pinned = INVALID_HANDLE_VALUE;
	if (argc > 3 && !strcmp(argv[2], "pin"))
		pinned = CreateFileA(argv[3], GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
	LogRotation rotation;
	bool rotated = RotateLogs(rotation);
	printf("%d %lu %s\n", rotated ? 1 : 0, rotated ? 0ul : rotation.error, rotation.step);
	if (pinned != INVALID_HANDLE_VALUE) CloseHandle(pinned);
	return 0;
}
''')
(work / "build.bat").write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'
                                'cl /nologo /std:c++17 /EHsc /W3 /WX rotate.cpp /Fe:rotate.exe >nul\nexit /b %errorlevel%\n')
subprocess.run(["/mnt/c/Windows/System32/cmd.exe", "/c", "build.bat"], cwd=work, check=True)
exe = work / "rotate.exe"


def slot(age):
    return "new_vegas_drivables.log" if age == 0 else "new_vegas_drivables.prev.log" if age == 1 else f"new_vegas_drivables.prev.{age}.log"


def fill(ages):
    for path in logs.iterdir():
        path.unlink()
    for age in ages:
        (logs / slot(age)).write_text(f"run {age}\n")


def contents():
    return {path.name: path.read_text() for path in logs.iterdir()}


def run(*extra):
    out = subprocess.run([str(exe), windows(logs), *extra], capture_output=True, text=True, check=True).stdout.split(maxsplit=2)
    return out[0] == "1", int(out[1]), out[2].strip() if len(out) > 2 else ""


class Reader:
    """A WSL tail -F on a log slot, a reader that can hold a slot open."""

    def __init__(self, age):
        self.path = logs / slot(age)
        self.process = subprocess.Popen(["tail", "-n", "0", "-F", str(self.path)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        fds = Path(f"/proc/{self.process.pid}/fd")
        for _ in range(200):
            if any(link.resolve() == self.path for link in fds.iterdir() if link.is_symlink()):
                return
            time.sleep(0.025)
        raise AssertionError(f"tail never opened {self.path.name}")

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.process.kill()
        self.process.wait()


def expect_shifted(before, label):
    after = contents()
    expected = {slot(age + 1): before[slot(age)] for age in range(SLOTS) if slot(age) in before}
    assert after == expected, f"{label}: {sorted(after)} != {sorted(expected)}"


full = range(SLOTS + 1)

fill(full)
with Reader(SLOTS):
    (logs / "incoming.log").write_text("incoming\n")
    moved, error, _ = run("replace", "incoming.log", slot(SLOTS))
    assert not moved and error == 5, f"a held slot must refuse replacement for this harness to mean anything, got {moved} {error}"
    (logs / "incoming.log").unlink()

for label, held in [("full, nothing held", []), ("full, oldest held", [SLOTS]), ("full, current held", [0]),
                    ("full, oldest middle and current held", [SLOTS, 17, 0])]:
    fill(full)
    before = contents()
    readers = [Reader(age) for age in held]
    try:
        rotated, error, step = run()
    finally:
        for reader in readers:
            reader.__exit__()
    assert rotated and not error, f"{label}: failed to {step} (error {error})"
    assert not (logs / slot(0)).exists(), f"{label}: the new run must open a fresh log"
    expect_shifted(before, label)

fill([0, 1, 2, 5, 9])
before = contents()
assert run()[0]
expect_shifted(before, "gaps")

fill(range(1, SLOTS + 1))
before = contents()
assert run() == (True, 0, "find new_vegas_drivables.log")
assert contents() == before, "no current log means nothing to rotate"

fill(full)
before = contents()
rotated, error, step = run("pin", slot(5))
assert not rotated and error == 32 and step == f"move {slot(5)} to {slot(6)}", (rotated, error, step)
after = contents()
expected = {slot(age): before[slot(age)] for age in range(6)} | {slot(age + 1): before[slot(age)] for age in range(6, SLOTS)}
assert after == expected, "a refusal keeps every run below it and the shifted runs above it"

print(f"PASS log rotation: {SLOTS} full slots rotate with WSL readers on the oldest, a middle and the current log; refusals name the step and error")
