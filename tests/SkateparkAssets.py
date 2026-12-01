"""The Thunderdome skatepark's meshes, collision, records and placement, as tools/validate_skatepark.py checks them."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import validate_skatepark  # noqa: E402

if __name__ == '__main__':
	validate_skatepark.main()
