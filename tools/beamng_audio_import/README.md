# BeamNG audio import

The import is deliberately two-stage. `import_pack.py` copies only the assigned, hash-verified source files into a deduplicated working set. `convert_for_fnv.py` then creates separate runtime derivatives; neither command writes to the purchased pack.

```bash
python3 tools/beamng_audio_import/import_pack.py \
  --pack "/path/to/pack.zip" \
  --assignments tools/beamng_audio_inventory/vehicle_assignments.json \
  --output "/path/to/working-set"

python3 tools/beamng_audio_import/convert_for_fnv.py \
  --working-set "/path/to/working-set"
```

The second command produces mono 44.1 kHz, signed 16-bit PCM WAV files under `runtime/`, a rewritten `NewVegasDrivablesAudio.fnv.ini`, and hash-linked CSV/JSON conversion reports. It applies one global 6 dB gain reduction, preserving relative levels between RPM nodes. Continuous banks receive a 50 ms raised-cosine circular crossfade; start and shutdown clips do not. Fully silent mapped placeholders retain their original duration.

Both stages refuse to overwrite completed output. Use a new working-set directory for another run.

A third stage stages the runtime package. `check_levels.py` solves a per-profile bus trim against the peak ceiling and the runtime's unity gain clamp, and `deploy_runtime.py` copies only the referenced converted files, drops the donors' silent sub-idle placeholder nodes, rejects implausible lifecycle transients, maps a donor bank that cannot reach the physical redline, applies measured node, bank, idle and lifecycle exceptions from `beamng_audio_inventory/runtime_calibrations.json`, and writes `config\NewVegasDrivablesAudio.ini` with `Data\Sound\...` paths.

Levels are solved against the profile the deployer actually emits, so staging runs twice:

```bash
ROOT="D:/Modding/VNV/mods/New Vegas Drivables"
python3 tools/beamng_audio_import/deploy_runtime.py --working-set "$WORK" --output-root "$ROOT" --emit-only
python3 tools/beamng_audio_import/check_levels.py --solve-prepared "$ROOT/config/NewVegasDrivablesAudio.ini" \
  --deployed-root "$ROOT" --json levels.json
python3 tools/beamng_audio_import/deploy_runtime.py --working-set "$WORK" --output-root "$ROOT" \
  --trims-json levels.json --bake-unreachable-gain
python3 tools/beamng_audio_import/check_levels.py --verify-deployed "$ROOT/config/NewVegasDrivablesAudio.ini" \
  --deployed-root "$ROOT"
```

`--emit-only` stages unbaked so the solve measures source levels and the bake does not compound.
Exhaust selection comes from `bProfileExhaust` in the vehicle config, never a manual list.

The DLL loads that file at configuration time and binds it per vehicle through `sAudioProfile`.
