#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
source_dir="$root/assets/source/parachute-liveries"
chute_work=$(mktemp -d)
trap 'rm -rf -- "$chute_work"' EXIT

#remove the flag's white matte without leaving a white fringe on the cloth
convert "$source_dir/references/ncr.png" -crop 580x226+0+0 +repage -alpha off \
    -fx 'min(1,(1-min(r,min(g,b)))/0.6)' "$chute_work/ncr-alpha.png"
convert "$source_dir/references/ncr.png" -crop 580x226+0+0 +repage -alpha off \
    -channel RGB -fx 'aa=min(1,(1-min(r,min(g,b)))/0.6); aa>0?(u-1+aa)/aa:0' \
    +channel "$chute_work/ncr-alpha.png" -alpha off -compose CopyOpacity \
    -composite -trim +repage -filter Lanczos -resize 1000x "$chute_work/ncr.png"

#the two flat source colours recover the original antialiased bull outline
convert "$source_dir/references/legion.png" -alpha off \
    -fx 'min(1,max(0,(g*255-9)/153))' "$chute_work/legion-alpha.png"
convert -size 1280x1280 xc:'#E3A207' "$chute_work/legion-alpha.png" \
    -alpha off -compose CopyOpacity -composite -trim +repage \
    -filter Lanczos -resize x570 "$chute_work/legion.png"

#the supplied black badge becomes a paint mask; its three gears are not redrawn
convert "$source_dir/references/brotherhood.jpg" -alpha off \
    -colorspace Gray -negate "$chute_work/brotherhood-alpha.png"
convert -size 1500x1755 xc:'#D8D5C8' "$chute_work/brotherhood-alpha.png" \
    -alpha off -compose CopyOpacity -composite -filter Lanczos \
    -resize x610 "$chute_work/brotherhood.png"

for faction in ncr legion brotherhood; do
    read -r width height < <(identify -format '%w %h\n' "$chute_work/$faction.png")
    x=$(((1774-width)/2))
    y=$(((692-height)/2))
    convert "$chute_work/$faction.png" -alpha extract "$chute_work/mask.png"
    convert "$source_dir/fabric/$faction.png" -crop "${width}x${height}+${x}+${y}" \
        +repage -colorspace Gray -auto-level -evaluate Multiply 0.45 \
        -evaluate Add 55% "$chute_work/wear.png"
    convert "$chute_work/$faction.png" -alpha off "$chute_work/wear.png" \
        -compose Multiply -composite "$chute_work/mask.png" \
        -alpha off -compose CopyOpacity -composite "$chute_work/paint.png"
    #weathering changes the paint colour, never the reference outline
    convert "$chute_work/paint.png" -alpha extract "$chute_work/paint-mask.png"
    compare -metric AE "$chute_work/mask.png" "$chute_work/paint-mask.png" null: 2>&1
    convert "$source_dir/fabric/$faction.png" "$chute_work/paint.png" \
        -geometry "+${x}+${y}" -compose Over -composite \
        -depth 8 "$source_dir/$faction.png"
    printf ' %s: original emblem %sx%s at %s,%s\n' "$faction" "$width" "$height" "$x" "$y"
done
