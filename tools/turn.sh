#!/bin/bash
# turn.sh <command ...> : one build at a time on this computer, whoever starts it and from whichever copy of the project, and with a low priority (several builds at once made the Mac stand still, 28 Dec 2026).
# A turn whose owner is gone is taken over. TURN_HELD=1 = we are inside one already.
[ -z "$TURN_HELD" ] || exec "$@"
L=/tmp/goodloader-build.turn; n=0
until mkdir "$L" 2>/dev/null; do p=$(cat "$L/pid" 2>/dev/null); [ -n "$p" ] && ! kill -0 "$p" 2>/dev/null && { rm -rf "$L"; continue; }; [ $((n++)) = 0 ] && echo "waiting for the other build" >&2; sleep 1; done
echo $$ > "$L/pid"; trap 'rm -rf "$L"' EXIT INT TERM
TURN_HELD=1 nice -n 12 "$@"
