#!/bin/bash
# Builds our test mods and the layer for the Mac, then runs good_check.asi in it: tests/good_check.sh [folder for the results]
cd "$(dirname "$0")/.." || exit 1; O=${1:-$(mktemp -d)}; mkdir -p "$O/o"
L=/opt/homebrew/opt/llvm@18/bin; S=$(xcrun --show-sdk-path)
export O CXX="$L/clang++ -arch x86_64 -mmacosx-version-min=14.0 -isysroot $S --sysroot=$S -std=c++17 -O1 -g -msse4.1 -fshort-wchar -fdeclspec -w -DVP_GAME_NUMBER=1002001 -Iport/win32 -Iport/pe -Iport/rt -Ihost/core -Ihost/ui -Iref/vise/sdk/include -I$O/i -Igame/common -Igame/01.002.001"
tests/mods/build.sh "$O" || exit 1
# the map's list of markers lies in the test, not at the game's address
{ grep -v BLIPS_POOL game/01.002.001/host_blips.h; echo 'extern "C" unsigned char g_test_blips[];'; echo '#define VP_BLIPS_POOL reinterpret_cast<uint64_t>(g_test_blips)'; } > "$O/blips"; mkdir -p "$O/i"; cmp -s "$O/blips" "$O/i/host_blips.h" || cp "$O/blips" "$O/i/host_blips.h"
one() { local o; o=$O/o/$(tr / _ <<< "$1").o; [ "$o" -nt "$1" ] || $CXX -c "$1" -o "$o" || echo "BUILD $1"; }; export -f one
ls port/pe/*.cpp | grep -v vicehook_frame > "$O/list"; ls port/win32/*.cpp port/web/*.cpp port/rt/{vfs,vfs_disk,folders,gamestore}.cpp port/dll/game_names.cpp host/core/tick.cpp host/ui/{cells,drawn,faces,font,pixels,made_images,bc7,decor}.cpp tests/good_check.cpp >> "$O/list"; xargs -P4 -I{} bash -c 'one {}' < "$O/list" | grep BUILD && exit 1
for f in except signals; do sed -e 's/\.hidden/.private_extern/' -e 's/vp_pe_/_vp_pe_/g' -e '/note.GNU-stack/d' port/pe/${f}_x64.S > "$O/$f.s"; done
for k in 400:selawk 600:selawksb 700:selawkb; do printf '.section __TEXT,__const\n.globl _vp_letters_%s\n.p2align 4\n_vp_letters_%s:\n.incbin "ref/selawik/%s.ttf"\n' ${k%:*} ${k%:*} ${k#*:}; done > "$O/letters.s"
# the C++ library is not built for the Mac: an empty table of names, so that nothing is found in it
printf '.data\n.globl _vp_cxx, _vp_cxx_end, _vp_cxx_names\n_vp_cxx:\n_vp_cxx_end:\n_vp_cxx_names: .long 0\n' >> "$O/letters.s"
as() { $L/clang -arch x86_64 -c "$1" -o "$O/o/$2.o"; }; as "$O/except.s" except; as "$O/signals.s" signals_x64; as "$O/letters.s" letters; as host/core/fiber_x64.S fiber; rm -f "$O/o/zero.o"
# what is left of the game answers 0
names() { $L/llvm-nm "$1" "$O"/o/*.o | awk '$NF ~ /^(__ZN?K?2vp|_vp_|_[a-z]+[A-Z])/ && !/:$/ { print $NF }' | sort -u; }
{ echo .text; comm -23 <(names -u) <(names --defined-only) | sed 's/.*/.globl "&"\n"&":/'; echo 'xorl %eax,%eax; xorl %edx,%edx; xorps %xmm0,%xmm0; ret'; } > "$O/zero.s"
as "$O/zero.s" zero && $CXX -o "$O/check" "$O"/o/*.o || exit 1
[ -n "$ONLY" ] && { "$O/check" "$O" $ONLY; exit; }
for w in needs rows deep deep_start good refusing lists blind dies52 dies68 third; do "$O/check" "$O" $w || exit 1; done
