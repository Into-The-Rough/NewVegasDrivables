#!/usr/bin/env python3
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
root=Path(__file__).resolve().parents[1]
with TemporaryDirectory(prefix='vehicle-garage-delivery-') as tmp:
    for name,flags in [('release',['-O2']),('sanitised',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]:
        exe=Path(tmp)/name
        subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-I',str(root),*flags,str(root/'tests/VehicleGarageDeliveryHarness.cpp'),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
