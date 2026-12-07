"""Exercise carried-board identity, inventory transfers and player drops."""
import os
import subprocess
import tempfile
from pathlib import Path


if __name__ == "__main__":
    source = Path(__file__).with_suffix(".cpp")
    with tempfile.TemporaryDirectory(prefix="carried-board-") as directory:
        binary = Path(directory) / "carried-board"
        subprocess.run([os.environ.get("CXX", "g++"), "-std=c++17", "-O2", str(source), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
