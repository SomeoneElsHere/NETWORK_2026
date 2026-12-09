#!/usr/bin/env bash
# ============================================================================
# Final demonstration starter script (CS 4390/5390 course project)
#
# Usage:
#   1. On the TRACKER computer: delete all .track files from the tracker's
#      shared folder, then start the tracker
#      (for a one-machine rehearsal, this script can do that itself --
#      see START_LOCAL_TRACKER in demo.cfg)
#   2. On the PEER computer:  ./start_demo.sh
#
# The script reads demo.cfg, generates one configuration file set per peer,
# then follows the demonstration timeline:
#   t=0:00   peers 1-2 start (seeders, send createtracker)
#   t=0:30   peers 3-8 start  (LIST + GET both files)
#   t=1:30   peers 9-13 start (LIST + GET both files); peers 1-2 terminate
#   exit     every peer holds both files; MD5 checksums are shown
# ============================================================================
set -u
cd "$(dirname "$0")"
source ./demo.cfg

PEER_BIN="$(realpath ../bin/peer/peer)"      # built with `make build_all` in the project root
TRACKER_BIN="$(realpath ../bin/tracker/tracker)"

[ "$PEER_IP" = "auto" ] && PEER_IP="$(hostname -I 2>/dev/null | awk '{print $1}')"
[ -z "$PEER_IP" ] && PEER_IP="127.0.0.1"

[ -x "$PEER_BIN" ] || { echo "peer binary not found at $PEER_BIN -- run 'make build_all' first"; exit 1; }

# ---------------------------------------------------------------- helpers --
log() { printf '[t+%02d:%02d] %s\n' "$((SECONDS/60))" "$((SECONDS%60))" "$*"; }

declare -a PEER_PIDS=()   # peer process PIDs, indexed by peer number

start_peer() { # <peer_number> <commands...>
    local n="$1"; shift
    local dir="$PEER_ROOT/peer$n"
    (
        for cmd in "$@"; do printf '%s\n' "$cmd"; done
        exec sleep 1000   # keep stdin open so the peer does not exit on EOF
    ) | ( cd "$dir" && exec "$PEER_BIN" ) > "$dir/peer.log" 2>&1 &
    PEER_PIDS[$n]=$!
    log "started Peer$n (pid ${PEER_PIDS[$n]}, log $dir/peer.log): $*"
}

cleanup() {
    log "cleaning up..."
    [ -n "${TRACKER_PID:-}" ] && kill "$TRACKER_PID" 2>/dev/null
    for pid in "${PEER_PIDS[@]:-}"; do [ -n "$pid" ] && kill "$pid" 2>/dev/null; done
    pkill -f 'sleep 1000' 2>/dev/null
    exit 130
}
trap cleanup INT TERM

# ------------------------------------------------------------------- prep --
log "peer computer IP: $PEER_IP    tracker: $TRACKER_IP:$TRACKER_PORT"

# All peer ports must be free (leftover peers from a previous run would claim them)
busy=""
for n in $(seq 1 "$PEER_COUNT"); do
    port=$((BASE_PEER_PORT + n - 1))
    if ss -tln 2>/dev/null | grep -q ":$port "; then
        busy="$busy $port"
    fi
done
if [ "$START_LOCAL_TRACKER" = "1" ] && ss -tln 2>/dev/null | grep -q ":$TRACKER_PORT "; then
    busy="$busy $TRACKER_PORT(tracker)"
fi
if [ -n "$busy" ]; then
    echo "These ports are already in use:$busy"
    echo "Stop the processes holding them (e.g. 'pkill -x peer; pkill -x tracker') and run this script again."
    exit 1
fi

# The tracker folder must be empty and peers 3-13 must hold no downloaded files
rm -rf "$PEER_ROOT"
mkdir -p "$PEER_ROOT"

# Per-peer working folders + configuration files (one set per peer).
# Peers 1-8 download at full speed (so both files are fully present in the
# swarm before peers 1-2 terminate); peers 9-13 are paced so their large-file
# download visibly exceeds 1 minute 20 seconds.
for n in $(seq 1 "$PEER_COUNT"); do
    dir="$PEER_ROOT/peer$n"
    if [ "$n" -ge "$BATCH3_START" ]; then
        chunk_delay="$CHUNK_DELAY_MS_LATE"
    else
        chunk_delay="$CHUNK_DELAY_MS_EARLY"
    fi
    mkdir -p "$dir/shared"
    printf '%s\n%s\n%s\n%s\n%s\n' \
        "$TRACKER_PORT" "$TRACKER_IP" "$UPDATE_INTERVAL" "$n" "$chunk_delay" \
        > "$dir/clientThreadConfig.cfg"
    printf '%s\n./shared/\n' "$((BASE_PEER_PORT + n - 1))" > "$dir/serverThreadConfig.cfg"
done
log "generated per-peer configuration files under $PEER_ROOT/ (peer1 example below)"
sed 's/^/        peer1 clientThreadConfig.cfg: /' "$PEER_ROOT/peer1/clientThreadConfig.cfg"

# Peer 1 shares only the small file; peer 2 shares only the large file
dd if=/dev/urandom of="$PEER_ROOT/peer1/shared/$SMALL_FILE" bs=1024 count="$SMALL_FILE_KB" status=none
dd if=/dev/urandom of="$PEER_ROOT/peer2/shared/$LARGE_FILE" bs=1M  count="$LARGE_FILE_MB"  status=none
SMALL_SIZE=$(stat -c%s "$PEER_ROOT/peer1/shared/$SMALL_FILE")
LARGE_SIZE=$(stat -c%s "$PEER_ROOT/peer2/shared/$LARGE_FILE")
SMALL_MD5=$(md5sum "$PEER_ROOT/peer1/shared/$SMALL_FILE" | cut -d' ' -f1)
LARGE_MD5=$(md5sum "$PEER_ROOT/peer2/shared/$LARGE_FILE" | cut -d' ' -f1)
log "staged $SMALL_FILE ($SMALL_SIZE bytes) in peer1/shared, $LARGE_FILE ($LARGE_SIZE bytes) in peer2/shared"

# ------------------------------------------------------- (optional) tracker --
if [ "$START_LOCAL_TRACKER" = "1" ]; then
    rm -rf "$TRACKER_WORKDIR"; mkdir -p "$TRACKER_WORKDIR/shared"
    printf '%s\n./shared/\n30\n' "$TRACKER_PORT" > "$TRACKER_WORKDIR/sconfig"
    ( cd "$TRACKER_WORKDIR" && exec "$TRACKER_BIN" ) > "$TRACKER_WORKDIR/tracker.log" 2>&1 &
    TRACKER_PID=$!
    log "local tracker started (pid $TRACKER_PID); its shared folder is empty: $(ls "$TRACKER_WORKDIR/shared" | wc -l) file(s)"
    sleep 1
fi

# ------------------------------------------------------------- t=0: batch 1 --
start_peer 1 "createtracker $SMALL_FILE $SMALL_SIZE Small_demo_file $SMALL_MD5 $PEER_IP $BASE_PEER_PORT"
start_peer 2 "createtracker $LARGE_FILE $LARGE_SIZE Large_demo_file $LARGE_MD5 $PEER_IP $((BASE_PEER_PORT + 1))"

# ------------------------------------------------------------- t=0:30 etc. --
get_both=( "REQ LIST" "GET $SMALL_FILE.track" "GET $LARGE_FILE.track" )

sleep "$BATCH2_DELAY"
for n in 3 4 5 6 7 8; do start_peer "$n" "${get_both[@]}"; done

sleep $((BATCH3_DELAY - BATCH2_DELAY))
for n in 9 10 11 12 13; do start_peer "$n" "${get_both[@]}"; done

# Peers 1-2 must terminate after peers 9-13 start (they print "PeerN terminated")
log "terminating peers 1-2; peers 3-13 continue downloading from each other"
kill -TERM "${PEER_PIDS[1]}" "${PEER_PIDS[2]}" 2>/dev/null

# ------------------------------------------------------------------ results --
log "waiting for peers 3-13 to complete both downloads..."
deadline=$((SECONDS + 240))
while [ "$SECONDS" -lt "$deadline" ]; do
    done_count=0
    for n in $(seq 3 "$PEER_COUNT"); do
        d="$PEER_ROOT/peer$n/shared"
        [ -f "$d/$SMALL_FILE" ] && [ "$(stat -c%s "$d/$SMALL_FILE")" = "$SMALL_SIZE" ] \
        && [ -f "$d/$LARGE_FILE" ] && [ "$(stat -c%s "$d/$LARGE_FILE")" = "$LARGE_SIZE" ] \
            && done_count=$((done_count + 1))
    done
    [ "$done_count" -eq $((PEER_COUNT - 2)) ] && break
    sleep 5
done

log "peers holding both files: $done_count/$((PEER_COUNT - 2))"
echo "======================================================================="
echo "  MD5 of the original large file (peer 2):   $LARGE_MD5"
[ -f "$PEER_ROOT/peer13/shared/$LARGE_FILE" ] && \
echo "  MD5 of peer 13's downloaded large file:  $(md5sum "$PEER_ROOT/peer13/shared/$LARGE_FILE" | cut -d' ' -f1)"
echo "  (peer 13 small file: $(md5sum "$PEER_ROOT/peer13/shared/$SMALL_FILE" 2>/dev/null | cut -d' ' -f1) | original $SMALL_MD5)"
echo "======================================================================="

# leave peers running so their screens stay up; Ctrl-C here ends everything
log "demo timeline complete; press Ctrl-C to stop all peers"
wait
