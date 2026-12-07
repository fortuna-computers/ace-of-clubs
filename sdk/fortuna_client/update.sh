#!/bin/sh
# Refresh the vendored copy of the graphics card's client library
# (fortuna_client.{h,c}, unchanged) from the card's repository, and record
# which commit it came from in SOURCE.
#
#   sdk/fortuna_client/update.sh        (FORTUNA_CARD: the card's repo,
#                                        default ~/prj/fortuna-graphics-card)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
card=${FORTUNA_CARD:-$HOME/prj/fortuna-graphics-card}
if [ ! -f "$card/client/fortuna_client.h" ]; then
    echo "update.sh: no client library in $card/client (set FORTUNA_CARD)" >&2
    exit 1
fi
cp "$card/client/fortuna_client.h" "$card/client/fortuna_client.c" "$here/"
commit=$(git -C "$card" log -1 --format='%h %ad %s' --date=short -- client/)
dirty=$(git -C "$card" status --porcelain -- client/)
{
    echo "Vendored unchanged from the Fortuna Graphics Card repository"
    echo "(https://github.com/fortuna-computers/fortuna-graphics-card),"
    echo "client/fortuna_client.{h,c}, by update.sh. Last commit touching client/:"
    echo "$commit"
    if [ -n "$dirty" ]; then
        echo "(with uncommitted changes in client/)"
    fi
} > "$here/SOURCE"
cat "$here/SOURCE"
