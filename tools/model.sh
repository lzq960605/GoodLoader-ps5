#!/bin/sh
# model.sh [-q] [-o out] <files>: what the loader's converter makes of streamed files of a PC mod, both sides and the PS5's rules (tools/model.cpp). Runs on the Mac, needs no console and no game.
set -eu
VP=$(cd "$(dirname "$0")/.." && pwd); T=${TMPDIR:-/tmp}/model-$(basename "$VP"); C=$VP/payload/convert; mkdir -p "$T"
if [ ! -x "$T/model" ] || [ -n "$(find "$C" "$VP/tools/model.cpp" "$VP/tools/model_rules.h" -newer "$T/model" -type f | head -1)" ]; then
    xcrun clang++ -std=c++17 -Wall -Wextra -O2 -o "$T/model" "$VP/tools/model.cpp" "$C/body.cpp" "$C/meshes.cpp" "$C/textures.cpp" "$C/cages.cpp" "$C/reuse.cpp"
fi
exec "$T/model" "$@"
