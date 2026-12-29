#!/bin/sh
# Quick check: compiles and links the in-game part for one game version (default 01.002.001) without the slow position test and without the loader.
# The full build is `make PS5_PAYLOAD_SDK=$PWD/sdk TMPDIR=<folder of your own>`.
set -eu
VP=$(cd "$(dirname "$0")/.." && pwd); T=${TMPDIR:-/tmp}/quick-$(basename "$VP"); mkdir -p "$T"
export PS5_PAYLOAD_SDK=${PS5_PAYLOAD_SDK:-$VP/sdk} VP_GAME=${1:-01.002.001} TMPDIR=$T DLL_MOD=- PORT=dll
exec "$VP/tools/turn.sh" sh "$VP/payload/build_blob.sh"
