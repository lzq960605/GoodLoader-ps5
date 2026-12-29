#!/bin/bash
# All tests that run on the Mac without the console, one after the other (several builds at once made the Mac stand still, tools/turn.sh). From anywhere: tests/run.sh, or tests/run.sh <names> for some of them
[ -n "$TURN_HELD" ] || exec "$(dirname "$0")/../tools/turn.sh" "$0" "$@"
ONLY=" $* "; wanted() { [ "$ONLY" = "  " ] || [[ "$ONLY" == *" $1 "* ]]; }
cd "$(dirname "$0")/.." || exit 1; O=$(mktemp -d); trap 'rm -rf "$O"' EXIT; X="xcrun clang++ -std=c++17 -Wall -Wextra"; W="-arch x86_64 -fshort-wchar -fdeclspec -Iport/win32 -Iport/pe -Iport/rt -Ihost/core"
go() { local n=$1; shift; wanted $n || return; "$@" -o "$O/$n" > "$O/$n.build" 2>&1 || { echo "BUILD $n: $(grep -m1 error "$O/$n.build" | cut -c1-150)"; return; }; if timeout 50 "$O/$n" > "$O/$n.out" 2>&1; then echo "ok    $n: $(tail -1 "$O/$n.out" | cut -c1-90)"; else echo "FAIL  $n: $(tail -2 "$O/$n.out" | tr '\n' ' ' | cut -c1-200)"; fi; }
for t in car_rules people_rules radio phone phonebook scripts zip storyflow; do go ${t}_test $X tests/${t}_test.cpp ; done
go mappings_test $X -arch x86_64 -O1 -fsanitize=undefined -Ihost/core tests/mappings_test.cpp
go zero_read_test $X -arch x86_64 -O1 -fsanitize=undefined -Iport/pe tests/zero_read_test.cpp
C="$X -O1 -fsanitize=undefined -fno-sanitize-recover=all"
go models_test $C tests/models_test.cpp payload/convert/*.cpp
go loose_test $C -Ihost/core tests/loose_test.cpp host/core/loose.cpp
go prepare_test $C tests/prepare_test.cpp payload/prepare.cpp payload/convert/*.cpp
go vfs_test xcrun clang++ -std=c++17 -Iport/rt -Ihost/core tests/vfs_test.cpp port/rt/folders.cpp
go drawlist_test $X -O1 -Ihost/ui tests/drawlist_test.cpp
go self_test $X $W -DVP_HAS_WIN32 tests/self_test.cpp
go clock_test $X $W tests/clock_test.cpp
go maker_test $X $W -Wno-ignored-attributes -Wno-unused-function tests/maker_test.cpp
P=port/pe; go crt_test $X $W -O1 -Wno-ignored-attributes -Itests tests/crt_test.cpp $P/win_crt.cpp $P/win_crt_text.cpp $P/win_crt_math.cpp $P/win_crt_bytes.cpp $P/win_crt_complex.cpp $P/win_conio.cpp $P/win_stdio.cpp $P/win_stream.cpp $P/win_vcruntime.cpp $P/win_undname.cpp $P/win_msvcrt.cpp $P/win_misc.cpp $P/win_path.cpp $P/win_file.cpp $P/win_kernel.cpp $P/win_sync.cpp $P/win_async.cpp $P/win_small.cpp $P/win_env.cpp $P/win_message.cpp $P/win_console.cpp $P/win_shell.cpp $P/win_absent.cpp port/win32/win32.cpp port/rt/vfs.cpp port/rt/vfs_disk.cpp port/rt/folders.cpp port/rt/gamestore.cpp
go note_test $X $W tests/note_test.cpp port/pe/guard.cpp port/pe/image.cpp
go spot_test $X $W tests/spot_test.cpp port/pe/guard.cpp port/pe/image.cpp payload/blob/log_line.cpp
go loader_test xcrun clang -Wall -Wno-unused-function -O1 -fsanitize=undefined -fsanitize-trap=undefined -Itests/game -Igame tests/loader_test.c
# pictures: with AIRBOAT_MOVIES=<folder with the game's gfxfontlib_efigs.gfx and input_icons.gfx> and AIRBOAT_STORE=<its ttdb_ui.ttpf> also against the game's own files
Q="$X -O2 -fsanitize=undefined -fno-sanitize-recover=all -arch x86_64 -msse4.1 -Ihost/ui -Ihost/core -Itests"; U=host/ui
go pictures_test $Q -Igame/common tests/pictures_test.cpp $U/font.cpp $U/cells.cpp $U/drawn.cpp $U/faces.cpp $U/pixels.cpp $U/made_images.cpp $U/bc7.cpp
go runs_test $Q -Igame/common -Igame/01.002.001 tests/runs_test.cpp $(ls $U/*.cpp | grep -v /ui.cpp)
go letters_test $Q -Igame/common tests/letters_test.cpp port/pe/letters.cpp $U/font.cpp $U/faces.cpp $U/cells.cpp $U/bc7.cpp
go sheet_test $Q -Wno-ignored-attributes -fshort-wchar -fdeclspec -Iport/win32 -Iport/pe -Iport/rt -Igame/01.002.001 tests/sheet_test.cpp port/pe/vicehook_photos.cpp port/pe/store.cpp port/pe/png_write.cpp port/web/picture.cpp port/dll/game_names.cpp $U/cells.cpp $U/drawn.cpp $U/bc7.cpp
go png_test $Q tests/png_test.cpp port/pe/png_write.cpp
go screenshot_test $Q tests/screenshot_test.cpp port/pe/screenshot.cpp
go swaps_test $Q tests/swaps_test.cpp $U/swaps.cpp
go catalog_test $Q -fshort-wchar -fdeclspec -Iport/win32 -Iport/pe -Iport/rt tests/catalog_test.cpp port/pe/vicehook_catalog.cpp port/pe/store.cpp port/dll/game_names.cpp $U/bc7.cpp
go store_test $Q tests/store_test.cpp port/pe/store.cpp port/dll/game_names.cpp $U/bc7.cpp
go mods_test xcrun clang -std=gnu11 -Wall -Wextra -Wno-unused-function -Itests/fake -Igame tests/mods_test.c
own() { local out; wanted $1 || return; mkdir -p "$O/$1.d"; if out=$(O="$O/$1.d"; eval "$(sed -n 2p "tests/$1.cpp" | sed 's|^// ||')" 2>&1); then echo "ok    $1: $(tail -1 <<< "$out")"; else echo "FAIL  $1: $(grep -vE 'warning|^ ' <<< "$out" | tail -2 | tr '\n' ' ' | cut -c1-200)"; fi; }
for t in good_check signal_test windows kernel widgets labels pauselayout rows keys gameui pc_entries pc_rows bridge weapons gravity cars air pools lock; do own $t ; done # these have their build line on top
wanted eh && { if r=$(sh tests/eh/run.sh "$O/eh" 2>&1); then echo "ok    eh: $(tail -1 <<< "$r" | sed 's|.*/||')"; else echo "FAIL  eh: $(tail -4 <<< "$r" | tr '\n' ' ' | cut -c1-300)"; fi; }
wanted cxx && { if r=$(sh tests/cxx/run.sh "$O/cxx" 2>&1); then echo "ok    cxx: $(tail -1 <<< "$r")"; else echo "FAIL  cxx: $(tail -4 <<< "$r" | tr '\n' ' ' | cut -c1-300)"; fi; }
wanted pause && { if r=$(bash tests/pause.sh 2>&1); then echo "ok    $(tail -1 <<< "$r")"; else echo "FAIL  pause: $(tail -3 <<< "$r" | tr '\n' ' ')"; fi; }
wanted signatures && { if r=$(bash tests/signatures.sh 2>&1); then echo "ok    $r"; else echo "FAIL  signatures: $(tail -3 <<< "$r" | tr '\n' ' ')"; fi; }
wanted no_mod_names && { if r=$(tests/no_mod_names.sh); then echo "ok    $r"; else echo "FAIL  $r"; fi; }
