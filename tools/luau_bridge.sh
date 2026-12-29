#!/bin/sh
# Cuts the UI bridge out of the pinned VISE header into port/pe/vise_luau_bridge.h (run again after a newer VISE is pinned in dependencies.sh).
set -eu
cd "$(dirname "$0")/.."; H=ref/vise/plugins/luau/include/vise_luau.h; O=port/pe/vise_luau_bridge.h
a=$(awk '/^typedef enum vise_luau_ui_color_target/{print NR; exit}' $H); e=$(awk '/^} vise_luau_ui_bridge_v1;/{print NR; exit}' $H); [ -n "$a" ] && [ -n "$e" ] || { echo "the bridge is not in $H any more"; exit 1; }
{ sed -n 1,4p $O; sed -n "${a},${e}p" $H; echo '}'; } > $O.new && mv $O.new $O
