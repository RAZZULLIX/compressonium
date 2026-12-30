#!/bin/sh
# Dispatch to the helper payload embedded in the sibling packed wrapper.
d=${0%/*}
[ "$d" = "$0" ] && d=.
w=${COMPRESSONIUM_XZLAUNCH:-$d/../compressonium.neif}
XZLAUNCH_HELPER=1 exec "$w" "$@"
