#!/usr/bin/env bash
#atlases for the vehicle death effects from the Leartes Explosion VFX source sheets
#the engine picks a random cell per particle from a square grid, so every sheet is re-tiled square
set -euo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
src=${LEARTES_EXPLOSION_SOURCE:-/mnt/d/plugins/WarzoneVFXFNV/source/explosion_exports}
out="$repo/mod/textures/drivables/particles"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$out"

#fireball: 10x5 portrait frames, cropped to their shared content box and squared into an 8x8 grid of 512 px cells
#sheets stay at 1024, the largest size the engine has been seen to sample cells from correctly
python3 "$repo/tools/build_leartes_explosion_sheet.py" "$src/T_Explosion02.unpacked" "$work/exp_atlas.png" 256 4
convert "$work/exp_atlas.png" -define dds:compression=dxt5 -define dds:mipmaps=11 "$out/leartes_explosion.dds"

#fire tongues: four frames of the 6x6 sheet as a 2x2 grid of 512 px cells, the engine samples large cells cleanly only on 2x2 grids
convert "$src/T_Fire_SubUV.unpacked" -crop 6x6@ +repage +adjoin "$work/fire_%02d.png"
for f in 07 13 20 27; do cp "$work/fire_$f.png" "$work/firepick_$f.png"; done
montage "$work"/firepick_*.png -tile 2x2 -geometry 512x512+0+0 -background black "$work/fire_atlas.png"
convert "$work/fire_atlas.png" -colorspace Gray -alpha off \( +clone \) -compose CopyOpacity -composite \
	-define dds:compression=dxt5 -define dds:mipmaps=11 "$out/leartes_fire.dds"

#smoke: 8x8 luminance sheet at 8192, every fourth frame re-tiled 4x4 at 512 px cells, flat colour so the
#compressor has nothing to band, the whole shape lives in the alpha
convert "$src/T_Smoke8x8_A.unpacked" -crop 8x8@ +repage +adjoin "$work/smk_%02d.png"
for f in 08 24 40 56; do cp "$work/smk_$f.png" "$work/pick_$f.png"; done
montage "$work"/pick_*.png -tile 2x2 -geometry 512x512+0+0 -background black "$work/smk_atlas.png"
convert "$work/smk_atlas.png" -colorspace Gray -alpha off \( +clone \) -compose CopyOpacity -composite \
	-channel RGB -evaluate multiply 0.72 +channel \
	-define dds:compression=dxt5 -define dds:mipmaps=11 "$out/leartes_smoke.dds"

#flare: single soft glow for embers and the flash
convert "$src/T_Flare.unpacked" -colorspace Gray -alpha off -resize 256x256 \( +clone \) -compose CopyOpacity -composite \
	-define dds:compression=dxt5 -define dds:mipmaps=9 "$out/leartes_flare.dds"

identify -format '%f %wx%h %[channels]\n' "$out"/leartes_*.dds
