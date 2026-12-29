#!/bin/sh
# Builds our C++ library (port/cxx), a test mod that uses it as Microsoft's headers do, and runs the mod: sh tests/cxx/run.sh [folder for the results]
set -eu
T=$(cd "$(dirname "$0")" && pwd); VP=$(cd "$T/../.." && pwd); O=${1:-${TMPDIR:-/tmp}/goodloader-cxx}; mkdir -p "$O"
L=/opt/homebrew/opt/llvm@18/bin; SDK=$(xcrun --show-sdk-path); P=$VP/port/pe
LLVM=$L sh "$VP/port/cxx/build.sh" "$O/lib"
# msvcp140.names: the hashes (tools/cxxnames.py) of all names the real msvcp140.dll exports. A slip in a declaration changes a name, and mods would lose the function in silence.
lost=$(awk '/\.long 0x/ {sub(",", "", $2); print $2}' "$O/lib/names.s" | sort | comm -13 - "$T/msvcp140.names" | wc -l | tr -d ' ')
[ "$lost" -le 2 ] || { echo "$lost names of msvcp140.dll are not served"; exit 1; }
sed -e 's/\.section .*/.section __CXX,__cxx/' -e 's/\.balign 16/.p2align 4/' -e 's/\.hidden/.private_extern/' -e 's/vp_cxx/_vp_cxx/g' "$O/lib/cxx.S" > "$O/cxx_mac.s"
sed -e 's/\.hidden/.private_extern/' -e 's/vp_pe_/_vp_pe_/g' -e '/note.GNU-stack/d' "$P/except_x64.S" > "$O/except_x64.s"
MAC="-arch x86_64 -mmacosx-version-min=14.0"
$L/clang $MAC -c "$O/except_x64.s" -o "$O/except_x64.o"; $L/clang $MAC -c "$O/cxx_mac.s" -o "$O/cxx_mac.o"; $L/clang $MAC -c "$VP/host/core/fiber_x64.S" -o "$O/fiber.o"
$L/clang++ $MAC -isysroot "$SDK" --sysroot="$SDK" -std=c++17 -O1 -g -fshort-wchar -fdeclspec -Wall -Wextra -Wno-ignored-attributes -Wno-unused-function -I"$VP/port/win32" -I"$P" -I"$VP/port/rt" -I"$VP/host/core" -I"$VP/tests" \
  -Wl,-segprot,__CXX,rwx,rwx -o "$O/host" "$T/host.cpp" "$P/cxx.cpp" "$P/except.cpp" "$P/vectored.cpp" "$P/image.cpp" "$O/except_x64.o" "$O/cxx_mac.o" "$O/fiber.o" \
  "$P/win_crt.cpp" "$P/win_crt_text.cpp" "$P/win_crt_math.cpp" "$P/win_crt_bytes.cpp" "$P/win_crt_complex.cpp" "$P/win_stdio.cpp" "$P/win_stream.cpp" "$P/win_vcruntime.cpp" "$P/win_undname.cpp" "$P/win_conio.cpp" "$P/win_msvcrt.cpp" "$P/win_misc.cpp" "$P/win_path.cpp" "$P/win_file.cpp" "$P/win_kernel.cpp" "$P/win_sync.cpp" "$P/win_pool.cpp" "$P/win_async.cpp" "$P/win_fiber.cpp" "$P/win_facts.cpp" "$P/win_env.cpp" "$P/win_message.cpp" "$P/win_console.cpp" "$P/win_shell.cpp" "$P/win_absent.cpp" "$P/win_locale.cpp" "$P/win_more.cpp" \
  "$VP/port/win32/win32.cpp" "$VP/port/rt/vfs.cpp" "$VP/port/rt/vfs_disk.cpp" "$VP/port/rt/folders.cpp" "$VP/port/rt/gamestore.cpp"
bad=0
x86_64-w64-mingw32-g++ -std=c++23 -O1 -s -shared -static -o "$O/mod_gcc.dll" "$T/gccmod.cpp" -lstdc++exp
"$O/host" "$O/mod_gcc.dll" > "$O/mod_gcc.txt" || bad=1
grep -vE " ok$" "$O/mod_gcc.txt" || true
MOD="$L/clang++ --target=x86_64-pc-windows-msvc -std=c++17 -fms-extensions -fexceptions -fcxx-exceptions -fno-threadsafe-statics -mno-stack-arg-probe -fno-stack-protector -nostdinc -Wall -Wextra -Wno-microsoft -Wno-unused-private-field -Wno-undefined-var-template"
$MOD -fno-rtti -DAPI= -c "$VP/port/cxx/typeinfo.cpp" -o "$O/typeinfo.obj" # a part of Microsoft's that every mod has in itself
for o in O2 O0; do # what the compiler puts into the mod itself and what it leaves to the library differs between the two
  $MOD -$o -c "$T/mod.cpp" -o "$O/mod.$o.obj"
  # a name the mod only takes the address of (__imp_) may be in itself as well: then the library must not bring the function a second time
  $L/llvm-nm -u "$O/mod.$o.obj" "$O/typeinfo.obj" | awk '$1 == "U" && $2 !~ /type_info/ {n = $2; if (!sub(/^__imp_/, "", n)) call[n] = 1; all[n] = 1} END {for (n in all) print n (call[n] ? "" : " DATA")}' | sort > "$O/imports.$o.txt"
  { echo 'LIBRARY MSVCP140.dll'; echo EXPORTS; cat "$O/imports.$o.txt"; } > "$O/all.$o.def"
  $L/llvm-dlltool -m i386:x86-64 -d "$O/all.$o.def" -l "$O/all.$o.lib"
  $L/lld-link /nologo /dll /nodefaultlib /entry:DllMainCRTStartup "/out:$O/mod_$o.dll" "$O/mod.$o.obj" "$O/typeinfo.obj" "$O/all.$o.lib"
  "$O/host" "$O/mod_$o.dll" > "$O/mod_$o.txt" || bad=1
  grep -vE " ok$" "$O/mod_$o.txt" || true
done
exit $bad
