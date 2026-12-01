#!/usr/bin/env bash
set -euo pipefail

repo_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
source_png="$repo_dir/assets/source/effects/tyre_skid_base.png"
atlas_png="$repo_dir/assets/source/effects/tyre_skid_d.png"
dds="$repo_dir/mod/textures/drivables/effects/tyre_skid_d.dds"
churn_atlas_png="$repo_dir/assets/source/effects/tyre_churn_d.png"
churn_dds="$repo_dir/mod/textures/drivables/effects/tyre_churn_d.dds"
work_dir=$(mktemp -d)
trap 'rm -rf -- "$work_dir"' EXIT

base_grey='#808080'
convert "$source_png" -channel RGB -fill "$base_grey" -colorize 100 +channel -type TrueColorAlpha \
	"$work_dir/base.png"
convert "$work_dir/base.png" -resize 256x256! -unsharp 0x0.7 "$work_dir/sharp.png"
convert -size 256x256 xc:white \
	-fx '(0.32+0.68*(0.5+0.5*sin((j+11*sin(i*0.035))*0.105)))*(0.80+0.20*(0.5+0.5*sin(i*0.041+j*0.019+1.7*sin(j*0.031))))' \
	-alpha copy "$work_dir/broken_mask.png"
convert "$work_dir/sharp.png" "$work_dir/broken_mask.png" \
	-compose DstIn -composite "$work_dir/broken.png"
convert "$work_dir/sharp.png" \
	-morphology Convolve '15x1:0.0666667,0.0666667,0.0666667,0.0666667,0.0666667,0.0666667,0.0666667,0.0666667,0.0666667,0.0666667,0.0666667,0.0666667,0.0666667,0.0666667,0.0666667' \
	-resize 118%x100% -gravity center -background none -extent 256x256 \
	-channel A -evaluate multiply 0.78 +channel "$work_dir/smear.png"
convert "$work_dir/base.png" -resize 148x256! -channel A -evaluate multiply 0.48 \
	+channel -gravity center -background none -extent 256x256 "$work_dir/light.png"
montage "$work_dir/sharp.png" "$work_dir/broken.png" \
	"$work_dir/smear.png" "$work_dir/light.png" -background none \
	-tile 2x2 -geometry 256x256+0+0 "$atlas_png"
convert "$atlas_png" -fill '#5a442f' -colorize 72 \
	-channel A -evaluate multiply 0.58 +channel "$churn_atlas_png"
convert "$atlas_png" -define dds:compression=dxt5 -define dds:mipmaps=10 "$dds"
convert "$churn_atlas_png" -define dds:compression=dxt5 \
	-define dds:mipmaps=10 "$churn_dds"
