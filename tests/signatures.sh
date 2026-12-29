#!/bin/bash
# Builds and runs tests/signatures.cpp: the tables of ViceHook's functions with their types instead of their addresses, against ref/vicehook/sdk/inc/main.h.
# Nothing of the layer runs, so whatever its functions call gets an empty place: the linker says what is missing.
cd "$(dirname "$0")/.." || exit 1
O=$(mktemp -d) && trap 'rm -r "$O"' EXIT
S=$(xcrun --show-sdk-path) C=/opt/homebrew/opt/llvm@18/bin/clang++
perl -ne 'print "P($1)\n" if /^VH_API\s+(?:VH_DEPRECATED\("[^"]*"\)\s*)?[\w\s\*]*?[\s\*](\w+)\(/' ref/vicehook/sdk/inc/main.h > "$O/public.inc"
F="-arch x86_64 -isysroot $S --sysroot=$S"
for f in tests/signatures.cpp port/pe/vicehook*.cpp; do
    $C $F -std=c++17 -O0 -w -fshort-wchar -fdeclspec -Iport/win32 -Iport/pe -Iport/rt -Itests -Ihost/core -Iref/vise/sdk/include -Igame/01.002.001 -Igame/common "-I$O" -include tests/signatures.h -c -o "$O/$(basename "$f").o" "$f" || exit 1
done
$C $F -Xlinker --no-demangle -o "$O/t" "$O"/*.o 2>&1 | sed -nE 's/^  "(.*)", referenced from:$/.globl \1@.zerofill __DATA,__common,\1,16,4/p' | tr '@' '\n' > "$O/rooms.s"
$C $F -o "$O/t" "$O"/*.o "$O/rooms.s" 2>&1 | grep -E "^Undefined|referenced from|error:" | head -8
"$O/t" "$@"
