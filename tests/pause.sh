#!/bin/bash
# Builds and runs tests/pause.cpp with the real tick, overlay, pages and rows. What they call beyond that gives 0: the linker says what is missing.
cd "$(dirname "$0")/.." || exit 1
O=$(mktemp -d) && trap 'rm -r "$O"' EXIT
C=/opt/homebrew/opt/llvm@18/bin/clang++ F="-arch x86_64 -isysroot $(xcrun --show-sdk-path) --sysroot=$(xcrun --show-sdk-path)"
for f in tests/pause.cpp host/ui/*.cpp host/core/tick.cpp host/core/fiber_x64.S port/rt/host_api.cpp port/pe/{settings_page,vicehook,vicehook_rows,vicehook_hud,pauselayout}.cpp; do
    $C $F $([ "${f##*.}" = S ] || echo -std=c++17) -O1 -w -fshort-wchar -fdeclspec -Ihost/ui -Ihost/core -Iport/win32 -Iport/pe -Iport/rt -Iport/web -Igame/01.002.001 -Igame/common -Igame -Ipayload -Ipayload/blob -c -o "$O/$(basename "$f").o" "$f" 2> "$O/why" || { grep -m3 error "$O/why"; exit 1; }
done
$C $F -Xlinker --no-demangle -o "$O/t" "$O"/*.o 2>&1 | sed -nE 's/^  "(.*)", referenced from:$/\1/p' > "$O/names"
{ echo .text; while read -r n; do echo ".globl $n"; case $n in *Family*|_vp_*|_g_*) echo ".zerofill __DATA,__common,$n,4096,4" ;; *) echo "$n: xorl %eax,%eax"; echo retq ;; esac; done < "$O/names"; } > "$O/rooms.s"
$C $F -o "$O/t" "$O"/*.o "$O/rooms.s" 2>&1 | grep -E "^Undefined|referenced from|error:|duplicate" | head -8
timeout 20 "$O/t" && timeout 20 "$O/t" one two | tail -1
