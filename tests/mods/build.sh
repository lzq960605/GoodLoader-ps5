#!/bin/sh
# Builds our own test mods (Windows x64, no C library) with Homebrew's clang and lld into OUT (default: here). ViceHook's header and the list of its functions come from ref/vicehook/sdk.
set -eu
cd "$(dirname "$0")"; OUT=${1:-.}; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p "$OUT/good_check/radio"
LL=${LLVM:-/opt/homebrew/opt/llvm@18/bin}; LINK=${LLD_LINK:-/opt/homebrew/bin/lld-link}; SDK=../../ref/vicehook/sdk
def() { { echo "LIBRARY $2"; echo EXPORTS; tr -s ' ' '\n' | sed 's/^/  /'; } > "$T/$1.def"; "$LL/llvm-dlltool" -m i386:x86-64 -d "$T/$1.def" -l "$T/$1.lib"; }
awk '!/^#/ { print $1 }' $SDK/abi/exports.txt | def vh ViceHook.dll
def k32 KERNEL32.dll << END
CreateFileA WriteFile ReadFile CloseHandle GetTickCount64 QueryPerformanceCounter QueryPerformanceFrequency GetModuleFileNameA GetLastError SetFilePointerEx GetFileSizeEx DeleteFileA GetFileAttributesA CreateDirectoryA RemoveDirectoryA
FindFirstFileA FindNextFileA FindClose WritePrivateProfileStringA GetPrivateProfileStringA GetPrivateProfileIntA CreateThread WaitForSingleObject GetExitCodeThread Sleep CreateEventA SetEvent
CreateMutexA ReleaseMutex CreateProcessA GetProcessHeap HeapAlloc HeapFree
END
echo WSAStartup WSACleanup WSAGetLastError socket | def ws2 WS2_32.dll
echo GdiplusStartup GdiplusShutdown GdipLoadImageFromFile GdipGetImageWidth GdipGetImageHeight GdipCreateBitmapFromScan0 GdipGetImageGraphicsContext GdipDeleteGraphics GdipDisposeImage GdipDrawImageRectRect | def gdip gdiplus.dll
echo _CxxThrowException __CxxFrameHandler3 | def crt VCRUNTIME140.dll
C="--target=x86_64-pc-windows-msvc -O1 -fno-builtin -Wall -Wextra -Wno-unused-function -isystem $SDK/inc -isystem ../../tools/shim"
"$LL/clang++" $C -fms-extensions -fexceptions -fcxx-exceptions -c good_check_cxx.cpp -o "$T/cxx.obj"
for m in good_test good_crash good_deep good_rows good_check; do
  "$LL/clang" $C -c "$m.c" -o "$T/$m.obj"
  "$LINK" /dll /nodefaultlib /entry:DllMain /subsystem:windows /out:"$OUT/$m.asi" "$T/$m.obj" $([ $m = good_check ] && echo "$T/cxx.obj") "$T"/*.lib > "$T/$m.log" 2>&1 || { cat "$T/$m.log"; exit 1; }
  echo "$m.asi $(wc -c < "$OUT/$m.asi" | tr -d ' ') bytes"
done
# a mod that brings a library of its own, and one it asks for later
for d in SDL3:SDL_GetVersion vise_core:vise_core_get_status d3d11:D3D11CreateDevice dxgi:SomethingNewFromDxgi advapi32:RegRenameKey kernel:"NoSuchCall GetLastError GetModuleHandleA LoadLibraryA GetProcAddress CreateThread ResumeThread Sleep GetTickCount OutputDebugStringA"; do
  n=${d%%:*}; dll=$n.dll; [ $n != kernel ] || dll=KERNEL32.dll; echo "${d#*:}" | def needs_$n $dll
done
printf 'LIBRARY zz_lib.dll\nEXPORTS\n  lib_value\n  lib_by_number @7 NONAME\n' > "$T/zz.def"
for m in zz_lib zz_late a_needs; do "$LL/clang" $C -c "$m.c" -o "$T/$m.obj"; done
"$LINK" /dll /nodefaultlib /entry:DllMain /subsystem:windows /def:"$T/zz.def" /implib:"$T/zz_import.lib" /out:"$OUT/zz_lib.dll" "$T/zz_lib.obj" > "$T/link.log" 2>&1 || { cat "$T/link.log"; exit 1; }
"$LINK" /dll /nodefaultlib /entry:DllMain /subsystem:windows /out:"$OUT/zz_late.dll" "$T/zz_late.obj" > "$T/link.log" 2>&1 || { cat "$T/link.log"; exit 1; }
"$LINK" /dll /nodefaultlib /entry:DllMain /subsystem:windows /out:"$OUT/a_needs.asi" "$T/a_needs.obj" "$T/zz_import.lib" "$T"/needs_*.lib > "$T/link.log" 2>&1 || { cat "$T/link.log"; exit 1; }
# what goes beside good_check.asi: its settings and three seconds of a soft tone for the radio
[ "$OUT" -ef . ] || cp good_check.ini "$OUT/"
python3 -I - "$OUT/good_check/radio/good_check.wav" << 'END'
import math, struct, sys, wave
n, rate = 66150, 22050
with wave.open(sys.argv[1], "wb") as w:
    w.setparams((1, 2, rate, n, "NONE", ""))
    w.writeframes(b"".join(struct.pack("<h", int(5000 * min(1, i / 4000, (n - i) / 4000) * math.sin(2 * math.pi * 330 * i / rate))) for i in range(n)))
END
