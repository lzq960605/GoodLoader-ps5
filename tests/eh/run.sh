#!/bin/sh
# Builds the exception tests and runs them: sh tests/eh/run.sh [folder for the results]
set -eu
T=$(cd "$(dirname "$0")" && pwd); VP=$(cd "$T/../.." && pwd); O=${1:-${TMPDIR:-/tmp}/airboat-eh}; mkdir -p "$O"
L=/opt/homebrew/opt/llvm@18/bin; SDK=$(xcrun --show-sdk-path)
CXX="$L/clang++ -arch x86_64 -mmacosx-version-min=14.0 -isysroot $SDK --sysroot=$SDK -std=c++17 -O2 -g -fshort-wchar -fdeclspec -fno-exceptions -fno-rtti -Wall -Wextra -Wno-unused-function -I$VP/port/win32 -I$VP/port/pe -I$VP/port/rt"
sed -e 's/\.hidden/.private_extern/' -e 's/vp_pe_/_vp_pe_/g' -e '/note.GNU-stack/d' "$VP/port/pe/except_x64.S" > "$O/except_x64.s"
$L/clang -arch x86_64 -mmacosx-version-min=14.0 -c "$O/except_x64.s" -o "$O/except_x64.o"
$CXX -o "$O/host" "$T/host.cpp" "$VP/port/pe/except.cpp" "$VP/port/pe/vectored.cpp" "$VP/port/pe/image.cpp" "$O/except_x64.o"
x86_64-w64-mingw32-g++ -std=c++17 -O2 -shared -static -o "$O/gcc.dll" "$T/dll.cpp" "$T/cases_cxx.cpp" "$T/cases_gcc.cpp"
x86_64-w64-mingw32-g++ -std=c++17 -O0 -shared -static -o "$O/gcc_O0.dll" "$T/dll.cpp" "$T/cases_cxx.cpp" "$T/cases_gcc.cpp"
printf 'LIBRARY VCRUNTIME140.dll\nEXPORTS\n_CxxThrowException\n__CxxFrameHandler3\n__CxxFrameHandler4\n__uncaught_exceptions\n_set_se_translator\n__C_specific_handler\nRaiseException\nRtlUnwindEx\nRtlCaptureContext\nRtlRestoreContext\nRtlLookupFunctionEntry\nRtlVirtualUnwind\n_setjmpex\nlongjmp\nmemcpy\nmemset\nstrlen\n' > "$O/all.def"
grep -v "Cxx" "$O/all.def" > "$O/some.def"
$L/llvm-dlltool -m i386:x86-64 -d "$O/all.def" -l "$O/all.lib"; $L/llvm-dlltool -m i386:x86-64 -d "$O/some.def" -l "$O/some.lib"
MSVC="$L/clang++ --target=x86_64-pc-windows-msvc -std=c++17 -fms-extensions -fexceptions -fcxx-exceptions -fno-threadsafe-statics -Wno-microsoft"
for o in O2 O0; do
  for f in dll cases_cxx cases_seh; do
    more=; [ $f != cases_seh ] || more=-fasync-exceptions # as cl /EHa: only then does catch see faults, and a fault may be translated
    $MSVC -$o $more -c "$T/$f.cpp" -o "$O/$f.$o.obj"
  done
  $MSVC -$o -fno-rtti -c "$T/msvc_rt.cpp" -o "$O/rt.$o.obj"; $MSVC -$o -fno-rtti -DEH_STATIC -c "$T/msvc_rt.cpp" -o "$O/rt_static.$o.obj"
  $L/lld-link /nologo /dll /nodefaultlib /entry:DllMainCRTStartup /out:"$O/msvc_$o.dll" "$O"/dll.$o.obj "$O"/cases_*.$o.obj "$O/rt.$o.obj" "$O/all.lib"
  $L/lld-link /nologo /dll /nodefaultlib /entry:DllMainCRTStartup /out:"$O/static_$o.dll" "$O"/dll.$o.obj "$O"/cases_*.$o.obj "$O/rt_static.$o.obj" "$O/some.lib"
done
for o in O2 O0; do python3 "$T/pack.py" "$O/msvc_$o.dll" "$O/packed_$o.dll"; done # the same with the tables __CxxFrameHandler4 reads
bad=0
for d in gcc gcc_O0 msvc_O2 msvc_O0 static_O2 static_O0 packed_O2 packed_O0; do "$O/host" "$O/$d.dll" > "$O/$d.txt" || bad=1; grep -vE " ok$" "$O/$d.txt" || true; done
exit $bad
