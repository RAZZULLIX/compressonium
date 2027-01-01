#!/bin/sh
# Dispatch to the helper payload embedded in the sibling packed wrapper.
self=$0
case $self in
  */*) ;;
  *) self=$(command -v -- "$self" 2>/dev/null || printf '%s' "$self") ;;
esac
d=$(CDPATH= cd -- "$(dirname -- "$self")" 2>/dev/null && pwd -P) || d=.
w=${COMPRESSONIUM_XZLAUNCH:-$d/../compressonium.neif}
XZLAUNCH_HELPER=1 exec "$w" "$@"
