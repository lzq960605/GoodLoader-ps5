#!/bin/bash
# GoodLoader loads a mod as it is. Keep mod-specific names, paths and checksums out of the loader.
# Fails when the name of a mod stands in a line of code. Comments may name one, as the source of a table or as the place where a fault was found.
cd "$(dirname "$0")/.." || exit 1
N='kerosene|homestead|fight.?club|supergta|superman|vi.?emotes|poseplug|quicksilver|nativefirst|first.?person.?mod|worldsmith|real.?vehicles|kiki.?menu|zombix|true.?hulls|motels|wardrobe.?studio|mimis|conformance|good_(test|crash|check)'
R=$(git grep -niE "$N" -- payload port host game/common tools | grep -vE '^[^:]+:[0-9]+:[[:space:]]*(//|\*|/\*|#)' )
[ -z "$R" ] && { echo "no mod names: ok"; exit 0; }
echo "code that knows a single mod:"; echo "$R" | cut -c1-200; exit 1
