# Drivables author kit

## The old-fashioned way

Make your NIF by hand, point a CONT record in your own ESP at it, and describe the vehicle in an INI. Manual NIF authoring is the main workflow.

1. Build the NIF with the required vehicle hierarchy, wheel controls and rigid-body collision.
2. Create a CONT record in your ESP with the NIF as its model.
3. Fill out the vehicle template with your form reference, measured geometry, driver pose, camera positions and handling. Add part definitions for any optional features.
4. Validate the files, package the mod and test it in game.

The HTML author guide in `docs/VEHICLE_ADDONS.html` covers the hierarchy, form types and pack layout. The kit supplies a blank definition template, validator and packager for your own model.

Extract `DrivablesAuthorKit.zip` and open a terminal in the extracted folder. The commands also work from a DrivablesNVSE checkout. Use 64-bit Python 3.10 or 3.12. The command and this `author_kit` directory can also be copied together into a standalone kit; its schema snapshots travel with it.

```bat
python -m pip install -r tools\author_kit\requirements.txt
python tools\drivables_author.py new --template road-car-v1 --id example.cars --output MyCars
python tools\drivables_author.py validate --pack MyCars --data "D:\SteamLibrary\steamapps\common\Fallout New Vegas\Data"
python tools\drivables_author.py package --pack MyCars --data "D:\SteamLibrary\steamapps\common\Fallout New Vegas\Data" --output MyCars.zip
```

`new` creates the folder layout and INI template for your own ESP, NIF and textures. Replace the TODO values with your measurements and choose an explicit driver pose. Geometry, driver fit and drivetrain fields are required; the template does not invent measurements. Add positive, decreasing `fGearRatioN` values for every active gear.

Put your ESP, NIF and textures under the project's `Data` directory. Its manifest lives at `Data/config/NewVegasDrivables/addons/<pack-id>/pack.ini`. `authoring.json` is the packaging file list: it names the exact plugin and assets to distribute. It does not describe or generate your model. Manifest-listed INIs are included automatically. Source scenes, scripts and other unlisted files are excluded. The ZIP contains Data-relative paths suitable for a mod manager; it does not add another Data layer.

`validate` checks manifest paths and identities, duplicate ownership, explicit measurements, scalar types, known keys, qualified forms, record types and loose model resources. With `--data`, it also checks installed dependency cycles and conflicting base/livery claims. This must be the resolved filesystem seen by the game. Finding a plugin on disk does not prove it is enabled in the load order.

NIF checks use `nifgen` or `pyffi`. They check the one-body rig's named nodes, root, rigid body, collision filters and referenced loose textures. Driver/transition KFs and local typed parts are checked when supplied. Missing tooling or resources produces **INCOMPLETE**, which blocks packaging. Engine RPM banks, one-shots and per-class impact banks validate their fields and loose WAV resources. Archive inspection and external feature-pack resolution are not implemented in this command yet. It does not silently certify those cases. Vanilla IDLE records are checked in their owning plugin; their game-supplied KF assets are not repackaged or inspected.

A pass is an offline file check. Driver pose, wheel motion, collision behavior, handling, camera placement and saving/loading still require an in-game check by the author.

## Examples and optional exporter

`examples/red-car` is a minimal original car. `examples/blue-car` adds a typed detachable bonnet and its own movable-static prop. Both deliberately use local FormID `001234` in separate ESPs. Their geometry and textures are original procedural assets, available under CC0-1.0. Nothing is copied from the shipped vehicle fleet.

Inspect the example NIFs and INIs as references for manual authoring. If you want to generate a simple starting model, the optional exporter reads body dimensions, wheel locations, mass, seat anchor, colour and drivetrain from source JSON. Export into a new output directory:

```bat
python tools\author_kit\export_road_car.py --source tools\author_kit\examples\red-car.json --output RedCar
python tools\author_kit\export_road_car.py --source tools\author_kit\examples\blue-car.json --output BlueCar
```

The exporter requires `pyffi`, `numpy`, `scipy`, and the included `build_phys_proxy.py` and `make_esp.py` helpers. It writes a new NIF and ESP; it does not read donor assets or touch the fleet. The examples have passed offline structural checks. Their appearance, fit and driving have **not** been tested in game. They are small authoring references, not finished vehicle mods. There is no custom engine sound, wreck or entry/exit animation.

The exporter is a procedural example generator, not a Blender scene converter. A general scene exporter, a Blender starter scene and a finished example with fitted animation/audio remain separate work.

## Maintaining the kit

Accepted scalar names come from the production `ConfigKeys.cpp`, minus the global settings in `VehicleAddonPolicy.h`. Required fields come from `VehicleAddonProfiles.cpp`. Feature names and types come from `VehicleFeatureDefinitions.cpp`. In a repository checkout these are read directly. Standalone kits use the generated JSON snapshots. Refresh them after editing the runtime parsers:

```bat
python tools\author_kit\schema.py
python -m unittest discover -s tools\author_kit\tests -v
```

The parity tests fail when source and snapshots differ. Numeric and cross-field validation has additional explicit offline checks; the native runtime parser remains authoritative.

The clean Windows test environment uses Python 3.10.5 x64, PyFFI 2.2.3, NumPy 2.2.6 and SciPy 1.15.3. These dependency versions are pinned in `requirements.txt`. The Linux development environment uses Python 3.12.3, PyFFI 2.2.3, NumPy 2.4.2 and SciPy 1.17.1. The kit supplies the small compatibility adapter needed for stock PyFFI on current Python; no package files are patched.
