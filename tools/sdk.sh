#!/bin/sh
# Builds sdk/, the console SDK of this project: the commit in sdk-src/ (dependencies.sh fetches it) with one change of ours, sdk-start.patch.
# The change: a program no longer looks for the record of the IOMMU before it starts. That search costs up to 25 s on firmware 11.40 and ended the program
# without a word when it found nothing. Only kernel_iommu_* and kernel_set_qaflags / secflags / targetid / utokflags need the record: nothing here calls them.
# Needs LLVM 18, git and make; the first time also wget and cmake (the SDK's own libcxx.sh fetches and builds the C++ library).
set -eu
VP=$(cd "$(dirname "$0")/.." && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
export LLVM_CONFIG="${LLVM_CONFIG:-$(brew --prefix llvm@18 2>/dev/null || echo /usr/lib/llvm-18)/bin/llvm-config}"
git -C "$VP/sdk-src" archive HEAD | tar -x -C "$WORK"
patch -d "$WORK" -p1 < "$VP/tools/sdk-start.patch"
make -C "$WORK" -j4 install DESTDIR="$VP/sdk" > "$VP/sdk-build.log" 2>&1 || { tail -20 "$VP/sdk-build.log" >&2; exit 1; }
[ -e "$VP/sdk/target/lib/libc++.a" ] || PS5_PAYLOAD_SDK="$VP/sdk" "$WORK/libcxx.sh"
echo "built: sdk"
