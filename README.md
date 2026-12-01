# New Vegas Drivables

The source for New Vegas Drivables, my vehicle and horse mod for Fallout: New Vegas. Cars, bikes, aircraft, boats, horses and a few less sensible ways to get around, done at engine level as an xNVSE plugin.

If you just want to play it, grab it from Nexus. This repo is for people who want to see how it works, fix something, or build their own vehicles for it.

- Nexus: https://www.nexusmods.com/newvegas/mods/100007
- Website, with the controls, the placement map and the modder pages: https://into-the-rough.github.io/new-vegas-drivables/

## What's here

- `Drivables.cpp`, `main.cpp`, `drivables/`, `dynamics/`, `audio/`, `camera/`, `commands/`, `src/`: the plugin. Driving physics, horses, traffic, races, the F10 menu and the rest.
- `internal/`, `nvse/`, `third_party/`: the NVSE headers and the bits I didn't write.
- `config/`: the INIs the plugin reads. Almost every number in the mod lives in here.
- `mod/`: the text side of the install (configs, menus, UIO). The meshes, textures and sounds aren't in the repo, they're in the Nexus download.
- `tools/`: the Python and shell tools that build the plugin's ESM, check vehicle profiles, bake assets and package releases.
- `tests/`: a lot of harnesses. Most are Python and some compile a C++ test with g++.
- `tools/author_kit/` and `docs/VEHICLE_ADDONS.html`: everything you need to add your own vehicle without touching the DLL.

## Building

You need Visual Studio 2022 (v143 toolset, C++20) and the DirectX SDK (June 2010) for d3dx9. Put the SDK's `Include` and `Lib\x86` contents in `lib\d3dx9\include` and `lib\d3dx9\lib`.

Always build Release, Win32. New Vegas is 32-bit.

```
MSBuild.exe DrivablesNVSE.vcxproj -p:Configuration=Release -p:Platform=Win32 -p:DrivablesMode=production
```

`DrivablesMode` is `developer` (the default, with extra logging and test switches), `tester` or `production` (what ships). The DLL and PDB end up in `Release\` and in `mod\NVSE\Plugins\`.

The post-build step copies everything into my own MO2 folder. It skips itself if you don't have `D:\Modding\VNV\mods`, so it won't do anything on your machine.

The ESM is generated, not hand-edited. `tools/make_esp.py` builds it from `tools/esp_manifest.json`.

## Making vehicles

Have a read of `docs/VEHICLE_ADDONS.html`, then use `tools/author_kit`. Add-on vehicles are a folder of INIs plus your assets, and they load without patching the plugin or the ESM.

## Licence

My code is GPLv3, see `LICENSE`. The models, animations and sounds from other people stay under their own licences. They're credited on the Nexus page and their licence files ship in the download under `docs\licenses`.

Patches and fixes are welcome. Don't reupload the mod.
