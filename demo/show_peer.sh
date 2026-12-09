#!/usr/bin/env bash
# Shows one peer's screen in a terminal window: the peer's log as it grows.
# Used by start_demo.sh (stage 1) for every peer listed in SHOW_PEERS; the
# window closes when this script is stopped (Ctrl-C in the main terminal).
cd "$(dirname "$0")"
source ./demo.cfg

n="${1:?usage: show_peer.sh <peer number>}"
file="$PEER_ROOT/peer$n/peer.log"

printf '\033]0;Peer %s\007' "$n"   # window title: "Peer N"

# -F: keep following even though the file is (re)created when the demonstration starts
tail -n +1 -F "$file" & pid=$!
trap 'kill "$pid" 2>/dev/null; exit 0' INT TERM
wait "$pid"
