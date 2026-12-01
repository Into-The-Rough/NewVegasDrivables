"""Exercise the production GSK wrappers in a standalone Win32 process, never FNV."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
work = root / 'build/support_mesh_welding'
work.mkdir(parents=True, exist_ok=True)


def win(path):
    return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()


for mode, flags in [('release', ['/O2']), ('rtc', ['/Od', '/RTC1'])]:
    exe = work / (mode + '.exe')
    command = subprocess.list2cmdline([
        'cl', '/nologo', '/std:c++17', '/EHsc', '/W4', '/MD', *flags,
        '/I' + win(root), win(root / 'tests/SupportMeshWeldingHarness.cpp'),
        '/Fo:' + win(work / (mode + '.obj')), '/Fe:' + win(exe),
        '/link', '/BASE:0x10000000', '/DYNAMICBASE:NO'])
    batch = work / (mode + '.bat')
    batch.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'
                     + command + '\nexit /b %errorlevel%\n')
    subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', win(batch)], cwd=work, check=True)
    subprocess.run([str(exe)], check=True)
    print(mode + ' passed', flush=True)
