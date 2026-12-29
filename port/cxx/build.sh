#!/bin/sh
# Builds our C++ library for Windows (msvcp140.dll and its companions, the casts of vcruntime140.dll) into the folder $1: cxx.dll, a DLL like any other,
# and cxx.S with cxx.bin, the same as it lies in memory once it is loaded. Needs clang, lld-link and the small tools of the same LLVM.
set -eu
VP=$(cd "$(dirname "$0")/../.." && pwd); O=$1; LLVM=${LLVM:-$(brew --prefix llvm@18 2>/dev/null || echo /usr/lib/llvm-18)/bin}
rm -rf "$O"; mkdir -p "$O"
FLAGS="--target=x86_64-pc-windows-msvc -std=c++17 -Oz -fms-extensions -fexceptions -fcxx-exceptions -fno-threadsafe-statics -fno-c++-static-destructors -mno-stack-arg-probe -fno-stack-protector \
 -nostdinc -Wall -Wextra -Wno-microsoft -Wno-unused-private-field -ffile-prefix-map=$VP/="
for f in "$VP"/port/cxx/*.cpp; do
  n=$(basename "${f%.cpp}"); more=; [ "$n" != typeinfo ] || more=-fno-rtti
  "$LLVM/clang++" $FLAGS $more -c "$f" -o "$O/$n.obj" &
done
wait
for f in "$VP"/port/cxx/*.cpp; do [ -f "$O/$(basename "${f%.cpp}").obj" ] || { echo "did not compile: $f"; exit 1; }; done
"$LLVM/llvm-readobj" --coff-directives "$O"/*.obj > "$O/directives.txt"
python3 "$VP/tools/cxxnames.py" names "$O/directives.txt" "$O/names.s"
"$LLVM/clang" --target=x86_64-pc-windows-msvc -c "$O/names.s" -o "$O/names.obj"
for f in "$O"/*.obj; do "$LLVM/llvm-objcopy" --remove-section=.drectve "$f"; done
# what is still open the tables of port/pe give, as they give it to a mod
"$LLVM/llvm-nm" --defined-only "$O"/*.obj 2>/dev/null | awk 'NF == 3 {print $3}' | sort -u > "$O/have.txt"
"$LLVM/llvm-nm" -u "$O"/*.obj | awk '$1 == "U" {print $2}' | sed 's/^__imp_//' | sort -u | comm -23 - "$O/have.txt" > "$O/imports.txt"
{ echo 'LIBRARY windows.dll'; echo EXPORTS; cat "$O/imports.txt"; } > "$O/windows.def"
"$LLVM/llvm-dlltool" -m i386:x86-64 -d "$O/windows.def" -l "$O/windows.lib"
"$LLVM/lld-link" /nologo /dll /nodefaultlib /entry:start /subsystem:windows /export:names,DATA /opt:ref /opt:icf /align:16 /filealign:16 /Brepro "/out:$O/cxx.dll" "$O"/*.obj "$O/windows.lib" > "$O/link.txt" 2>&1 || { cat "$O/link.txt"; exit 1; }
python3 "$VP/tools/cxxnames.py" lay "$O/cxx.dll" "$O/cxx.bin" "$O/cxx.S"
