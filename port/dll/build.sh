. "$VP/port/rt/build.sh"
DLL_MOD=${DLL_MOD:--}
if [ "$DLL_MOD" = - ]; then DLL_MOD=$OUT/ninguno; mkdir -p "$DLL_MOD/mods"; fi
case "$DLL_MOD" in /*) ;; *) DLL_MOD=$VP/$DLL_MOD;; esac
[ -d "$DLL_MOD/mods" ] || { echo "there is no $DLL_MOD/mods"; exit 1; }
python3 "$VP/tools/filespak.py" "$DLL_MOD" "$OUT/dll" "$OUT/files.pak"
python3 "$VP/tools/bundle.py" "$OUT/bundle.bin" "" "$OUT/dll"
DLL_ROOM=$(python3 "$VP/tools/dllroom.py" "$OUT/dll/mods" "$OUT/dll/plugins" "$OUT"/dll/packages/*/plugins)

  port_cc "$VP/port/dll/pages.cpp" p_pages
  for f in base raster font picture; do
    far_cc "$VP/port/web/$f.cpp" "w_$f" -Wall -Wextra -O2
  done
far_cc "$VP/port/dll/game_names.cpp" p_game_names
port_cc "$VP/port/dll/loose_files.cpp" p_loose_files -I"$VP/host/core"
port_cc "$VP/port/dll/originals.cpp" p_originals -I"$VP/host/core"
port_cc "$VP/port/dll/sheet_search.cpp" p_sheet_search -I"$VP/host/core"
for k in 400:selawk 600:selawksb 700:selawkb; do
  printf '    .section .lrodata.letters,"al",@progbits\n    .globl vp_letters_%s\n    .hidden vp_letters_%s\n    .balign 16\nvp_letters_%s:\n    .incbin "%s"\n' ${k%%:*} ${k%%:*} ${k%%:*} "$VP/ref/selawik/${k#*:}.ttf"
done > "$OUT/letters.S"
$CLANG --target=x86_64-unknown-freebsd -c "$OUT/letters.S" -o "$P/p_letters.o"
# Pack the version's text table in the build directory.
python3 "$VP/tools/pcmap.py" --pack "$GAME/pc_rows.tsv" "$OUT/pc_rows.bin"
printf '    .section .lrodata.pc_rows,"al",@progbits\n    .balign 16\nvp_pc_rows:\n    .incbin "%s"\nvp_pc_rows_end:\n    .section .data.pc_rows,"aw",@progbits\n    .globl vp_pc_rows_at\n    .hidden vp_pc_rows_at\n    .balign 8\nvp_pc_rows_at:\n    .quad vp_pc_rows, vp_pc_rows_end\n' "$OUT/pc_rows.bin" > "$OUT/pc_rows.S"
$CLANG --target=x86_64-unknown-freebsd -c "$OUT/pc_rows.S" -o "$P/p_pc_rows.o"
# the C++ library for mods: the same for every game version, so the builds that come after this one take it from here
[ -f "${VP_CXX:-}/cxx.S" ] || { export VP_CXX="$OUT/cxx"; LLVM=$(dirname "$CLANG") sh "$VP/port/cxx/build.sh" "$VP_CXX"; }
$CLANG --target=x86_64-unknown-freebsd -c "$VP_CXX/cxx.S" -o "$P/p_cxx_library.o"

PORT_FLAGS="$(echo "$PORT_FLAGS" | sed 's/x86_64-sie-ps5/x86_64-unknown-freebsd/; s/-fvisibility-nodllstorageclass=hidden//') \
 -msse4.1 -fshort-wchar -fdeclspec -I$VP/port/win32 -I$VP/port/pe -I$VP/ref/vise/sdk/include -I$GAME -Wall -Wextra -DVP_DLL_ROOM=$DLL_ROOM"
for f in "$VP"/port/pe/*.cpp; do
  case "$f" in */._*) continue;; esac
  quick=; case "$f" in */win_gdiplus.cpp) quick=-O2;; esac
  port_cc "$f" "pe_$(basename "${f%.cpp}")" -fno-builtin-malloc $quick
done
port_cc "$VP/port/win32/win32.cpp" p_win32 -fno-builtin
port_cc "$VP/port/win32/pcimage.cpp" p_pcimage
wait
for f in except_x64 signals_x64; do $CLANG --target=x86_64-unknown-freebsd -c "$VP/port/pe/$f.S" -o "$P/pe_$f.o"; done
port_finish
