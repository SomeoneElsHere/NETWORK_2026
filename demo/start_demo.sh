#!/usr/bin/env bash
# ============================================================================
# Final demonstration script (CS 4390/5390 course project), in two stages:
#
# Stage 1 -- before your turn (not part of the 5 minutes):
#   ./start_demo.sh prepare
#     - builds the programs (make build_all)
#     - shows the IP addresses of the two computers
#     - empties the tracker's folder (over SSH when TRACKER_SSH is set in
#       demo.cfg; otherwise prints what to do on the tracker computer)
#     - recreates peers/peerN: configuration files, Peer 1 sharing only the small
#       file, Peer 2 only the large file, Peers 3-13 with empty shared folders
#     - shows a configuration file, the shared files and their MD5 checksums
#     - opens one terminal window per shown peer (SHOW_PEERS) in advance, each
#       following that peer's screen
#
# Stage 2 -- during the demo (about 3 1/2 minutes):
#   ./start_demo.sh run
#     - makes sure the tracker is running on the tracker computer: starts it over
#       SSH when TRACKER_SSH is set and nothing is listening yet; otherwise waits
#       until you start it there
#     - waits for a key press ("press any key to start"), so the tracker and the
#       windows can be shown first; the timeline starts with the key press
#     - t=0:00  Peers 1-2 start (createtracker); shows the two .track files the
#              tracker created on disk (when TRACKER_SSH is set)
#     - t=0:30  Peers 3-8 start  (REQ LIST, then GET for both files)
#     - t=1:30  Peers 9-13 start (same); then Peers 1-2 terminate
#     - waits for Peers 3-13 to finish, shows Peer 13's shared folder and
#       compares the MD5 checksum of its large file with the original's
#
# ./start_demo.sh without an argument runs stage 1 and then stage 2 (rehearsal).
#
# Every peer's screen is written to peers/peerN/peer.log and shown in a window per
# peer listed in SHOW_PEERS (PEER_TERMINAL selects the terminal emulator; "none"
# turns the windows off -- then show logs yourself with "tail -f peers/peerN/peer.log").
# With LIVE_VIEW=1 this terminal also echoes every event line of every peer
# (per-chunk "downloading" lines stay in the logs).
# ============================================================================
set -u
cd "$(dirname "$0")"
source ./demo.cfg

PEER_BIN="$(realpath ../bin/peer/peer)"        # built by stage 1 (make build_all)
TRACKER_BIN="$(realpath ../bin/tracker/tracker)"  # only used by a local tracker (START_LOCAL_TRACKER=1)
PEER_TERMINAL="${PEER_TERMINAL-auto}"           # terminal emulator for the peer windows (command prefix); "auto" = detected, "none" = no windows
SHOW_PEERS="${SHOW_PEERS:-1 2 5 13}"             # peers whose screens get a window ("all" = every peer)
LIVE_VIEW="${LIVE_VIEW:-1}"                     # 1: echo every peer's event lines in this terminal
TRACKER_SSH="${TRACKER_SSH:-}"                  # optional: SSH host of the tracker computer
TRACKER_DIR="${TRACKER_DIR:-}"                 # project folder on the tracker computer (relative to the home folder)
SSH_OPTS=(-o BatchMode=yes -o ConnectTimeout=5)
SSH_OK=0


# ---------------------------------------------------------------- helpers --
log() { printf '[t+%02d:%02d] %s\n' "$((SECONDS/60))" "$((SECONDS%60))" "$*"; }
show() { printf '        %s\n' "$*"; }        # indented detail lines (file contents, addresses)
fail() { echo "ERROR: $*" >&2; exit 1; }

# Runs a command on the tracker computer; returns non-zero when SSH is not usable
on_tracker() {
    [ -n "$TRACKER_SSH" ] && [ "$SSH_OK" = "1" ] || return 1
    ssh "${SSH_OPTS[@]}" "$TRACKER_SSH" "$@"
}

# Determines whether the tracker server accepts connections
tracker_listening() { (exec 3<>"/dev/tcp/$TRACKER_IP/$TRACKER_PORT") 2>/dev/null; }

check_tracker_ssh() {
    [ -n "$TRACKER_SSH" ] || return 0
    if ssh "${SSH_OPTS[@]}" "$TRACKER_SSH" true 2>/dev/null; then
        SSH_OK=1
    else
        SSH_OK=0
        echo "WARNING: cannot reach the tracker computer with 'ssh $TRACKER_SSH'; its folder must be emptied and its tracker started by hand." >&2
    fi
}

declare -a PEER_PIDS=()     # peer process PIDs, indexed by peer number
declare -a WINDOW_PIDS=()   # PIDs of the terminal windows showing peers' logs
LIVE_PID=""

start_peer() { # <peer_number> <commands...>
    local n="$1"; shift
    local dir="$PEER_ROOT/peer$n"
    (
        for cmd in "$@"; do printf '%s\n' "$cmd"; done
        exec sleep 1000   # keep stdin open so the peer does not exit on EOF
    ) | ( cd "$dir" && exec "$PEER_BIN" ) > "$dir/peer.log" 2>&1 &
    PEER_PIDS[$n]=$!
    log "Peer$n started (log $dir/peer.log): $*"
}

detect_terminal() {   # terminal emulator for the peer windows: a command prefix followed by the command to run
    [ "$PEER_TERMINAL" != "none" ] || return 1
    if [ "$PEER_TERMINAL" = "auto" ]; then
        local t
        for t in gnome-terminal konsole xterm kitty alacritty; do
            command -v "$t" >/dev/null 2>&1 || continue
            case "$t" in
                gnome-terminal) PEER_TERMINAL="gnome-terminal --" ;;
                konsole)          PEER_TERMINAL="konsole -e" ;;
                xterm|alacritty)  PEER_TERMINAL="$t -e" ;;
                kitty)            PEER_TERMINAL="kitty" ;;
            esac
            return 0
        done
        return 1
    fi
    return 0
}

open_peer_windows() {   # one window per shown peer (SHOW_PEERS), following the peer's log as it grows
    detect_terminal || return 1
    local n list=()
    if [ "$SHOW_PEERS" = "all" ]; then list=($(seq 1 "$PEER_COUNT")); else list=($SHOW_PEERS); fi
    for n in "${list[@]}"; do
        # show_peer.sh titles the window "Peer N" and follows the log; stopping it closes the window
        $PEER_TERMINAL bash "$(realpath show_peer.sh)" "$n" >/dev/null 2>&1 &
        WINDOW_PIDS+=($!)
    done
    log "opened ${#list[@]} terminal window(s) ($PEER_TERMINAL) showing the screens of: ${list[*]}"
}

close_peer_windows() {
    local pid
    for pid in "${WINDOW_PIDS[@]:-}"; do [ -n "$pid" ] && kill "$pid" 2>/dev/null; done
    pkill -f "[s]how_peer.sh" 2>/dev/null   # stops the window scripts (and their windows), also from an earlier stage 1
}

start_live_view() {
    [ "$LIVE_VIEW" = "1" ] || return 0
    if ! command -v python3 >/dev/null 2>&1; then
        echo "WARNING: python3 not found; the live view is off (peer logs: $PEER_ROOT/peerN/peer.log)" >&2
        return 0
    fi
    local files=() n
    for n in $(seq 1 "$PEER_COUNT"); do files+=("$PEER_ROOT/peer$n/peer.log"); done
    if [ "$START_LOCAL_TRACKER" = "1" ]; then files+=("$TRACKER_WORKDIR/tracker.log"); fi
    # Whole lines only, so output written by many peers at once is never shown as fragments
    python3 live_view.py "${files[@]}" &
    LIVE_PID=$!
    log "live view on: every event line of every peer is echoed here (per-chunk lines only in the log files)"
}

cleanup() {
    log "cleaning up..."
    [ -n "$LIVE_PID" ] && kill "$LIVE_PID" 2>/dev/null
    close_peer_windows
    [ -n "${TRACKER_PID:-}" ] && kill "$TRACKER_PID" 2>/dev/null
    for pid in "${PEER_PIDS[@]:-}"; do [ -n "$pid" ] && kill "$pid" 2>/dev/null; done
    pkill -f 'sleep 1000' 2>/dev/null
    exit 130
}
trap cleanup INT TERM

measure_shared_files() {   # sizes and MD5 checksums of the two files the seeds share
    SMALL_SIZE=$(stat -c%s "$PEER_ROOT/peer1/shared/$SMALL_FILE")
    LARGE_SIZE=$(stat -c%s "$PEER_ROOT/peer2/shared/$LARGE_FILE")
    SMALL_MD5=$(md5sum "$PEER_ROOT/peer1/shared/$SMALL_FILE" | cut -d' ' -f1)
    LARGE_MD5=$(md5sum "$PEER_ROOT/peer2/shared/$LARGE_FILE" | cut -d' ' -f1)
}

resolve_addresses() {   # TRACKER_IP / PEER_IP: a value from demo.cfg, or "auto" (see demo/pick_addresses.py)
    local tracker_addrs=""
    if [ "$TRACKER_IP" = "auto" ]; then
        [ "$SSH_OK" = "1" ] || fail "TRACKER_IP=auto needs the tracker computer (set TRACKER_SSH in demo.cfg), or set TRACKER_IP to the tracker computer's address"
        tracker_addrs=$(on_tracker 'hostname -I' 2>/dev/null) || fail "cannot list the addresses of the tracker computer"
    fi
    eval "$(python3 pick_addresses.py --tracker-ip "$TRACKER_IP" ${tracker_addrs:+--tracker-addrs "$tracker_addrs"})" \
        || fail "could not determine the addresses (demo/pick_addresses.py)"
}

write_peer_configs() {   # one configuration file set per peer, for the current addresses
    local n dir chunk_delay
    for n in $(seq 1 "$PEER_COUNT"); do
        dir="$PEER_ROOT/peer$n"
        # Peers 1-8 download at full speed (so both files are fully present in the
        # swarm before peers 1-2 terminate); peers 9-13 are paced so their large-file
        # download visibly exceeds 1 minute 20 seconds.
        if [ "$n" -ge "$BATCH3_START" ]; then chunk_delay="$CHUNK_DELAY_MS_LATE"; else chunk_delay="$CHUNK_DELAY_MS_EARLY"; fi
        mkdir -p "$dir/shared"
        printf '%s\n%s\n%s\n%s\n%s\n' \
            "$TRACKER_PORT" "$TRACKER_IP" "$UPDATE_INTERVAL" "$n" "$chunk_delay" > "$dir/clientThreadConfig.cfg"
        printf '%s\n./shared/\n' "$((BASE_PEER_PORT + n - 1))" > "$dir/serverThreadConfig.cfg"
    done
}

# ------------------------------------------------- stage 1: before your turn --
stage_prepare() {
    log "stage 1 (before your turn): preparing the peer computer for the demonstration"
    check_tracker_ssh
    resolve_addresses

    # Build the programs with the makefile (no-op when already up to date)
    ( cd .. && make build_all >/dev/null ) || fail "build failed; run 'make build_all' in the project folder and check the errors"
    [ -x "$PEER_BIN" ] || fail "peer binary not found at $PEER_BIN"
    log "programs built: $PEER_BIN, $TRACKER_BIN"

    # The IP addresses of the two computers
    log "peer computer:    $(hostname)   IP address(es): $(hostname -I 2>/dev/null | tr -s ' ')"
    if [ "$SSH_OK" = "1" ]; then
        log "tracker computer: $TRACKER_SSH   IP address(es): $(ssh "${SSH_OPTS[@]}" "$TRACKER_SSH" 'hostname -I' 2>/dev/null | tr -s ' ')"
    else
        log "tracker computer: $TRACKER_IP (tracker server port $TRACKER_PORT)"
    fi

    # All peer ports must be free (leftover peers from a previous run would claim them)
    local busy="" n port
    for n in $(seq 1 "$PEER_COUNT"); do
        port=$((BASE_PEER_PORT + n - 1))
        if ss -tln 2>/dev/null | grep -q ":$port "; then busy="$busy $port"; fi
    done
    if [ "$START_LOCAL_TRACKER" = "1" ] && ss -tln 2>/dev/null | grep -q ":$TRACKER_PORT "; then
        busy="$busy $TRACKER_PORT(tracker)"
    fi
    [ -n "$busy" ] && fail "these ports are already in use:$busy -- stop the processes holding them (e.g. 'pkill -x peer; pkill -x tracker') and run this again"
    close_peer_windows

    # The tracker's folder must be empty (delete all tracker files)
    if [ "$START_LOCAL_TRACKER" = "1" ]; then
        rm -rf "$TRACKER_WORKDIR"; mkdir -p "$TRACKER_WORKDIR/shared"
        log "local tracker folder emptied ($TRACKER_WORKDIR/shared)"
    elif [ "$SSH_OK" = "1" ]; then
        local count
        count=$(on_tracker "cd '$TRACKER_DIR' && mkdir -p shared && rm -f shared/*.track && ls shared | wc -l" 2>/dev/null) || count="?"
        log "tracker folder on $TRACKER_SSH emptied ($TRACKER_DIR/shared now holds $count file(s))"
    else
        log "on the tracker computer: delete all *.track files from the tracker's shared folder before the demo"
    fi

    # Peer folders: configuration files, and only the files the seeds share
    rm -rf "$PEER_ROOT"
    mkdir -p "$PEER_ROOT"
    write_peer_configs
    dd if=/dev/urandom of="$PEER_ROOT/peer1/shared/$SMALL_FILE" bs=1024 count="$SMALL_FILE_KB" status=none
    dd if=/dev/urandom of="$PEER_ROOT/peer2/shared/$LARGE_FILE" bs=1M count="$LARGE_FILE_MB" status=none
    measure_shared_files
    log "Peer 1 shares only $SMALL_FILE ($SMALL_SIZE bytes); Peer 2 shares only $LARGE_FILE ($LARGE_SIZE bytes); Peers 3-$PEER_COUNT start with empty shared folders"

    # Briefly show the configuration files
    log "configuration files (Peer 1):"
    show "peers/peer1/clientThreadConfig.cfg: tracker port $TRACKER_PORT, tracker IP $TRACKER_IP, updatetracker every ${UPDATE_INTERVAL}s, peer number 1, chunk delay ${CHUNK_DELAY_MS_EARLY}ms"
    show "peers/peer1/serverThreadConfig.cfg: listens on port $BASE_PEER_PORT, shared folder ./shared/"
    if [ "$SSH_OK" = "1" ]; then
        show "tracker computer $TRACKER_DIR/sconfig: $(on_tracker "cd '$TRACKER_DIR' && tr '\n' ' ' < sconfig" 2>/dev/null)"
    fi

    # The MD5 command, and the checksums of the two original files
    log "MD5 command ready:  md5sum <file>"
    log "MD5 of the originals: $SMALL_FILE $(md5sum "$PEER_ROOT/peer1/shared/$SMALL_FILE" | cut -d' ' -f1)   $LARGE_FILE $(md5sum "$PEER_ROOT/peer2/shared/$LARGE_FILE" | cut -d' ' -f1)"

    # Terminals to show the peers' screens, opened in advance
    if ! open_peer_windows; then
        log "peer screens: open terminals and run  tail -f $PEER_ROOT/peerN/peer.log  for the peers to show (all events are echoed here as well)"
    fi

    touch "$PEER_ROOT/.prepared"
    log "stage 1 done (addresses are chosen again by 'run', in case the network changed). During the demo: start the tracker on the tracker computer, then run  ./start_demo.sh run  and press a key to start"
}

# ---------------------------------------------------- stage 2: the demonstration --
ensure_tracker() {
    if tracker_listening; then
        log "tracker server already running on the tracker computer ($TRACKER_IP:$TRACKER_PORT)"
        return 0
    fi
    if [ "$START_LOCAL_TRACKER" = "1" ]; then
        rm -rf "$TRACKER_WORKDIR"; mkdir -p "$TRACKER_WORKDIR/shared"
        printf '%s\n./shared/\n30\n' "$TRACKER_PORT" > "$TRACKER_WORKDIR/sconfig"
        ( cd "$TRACKER_WORKDIR" && exec "$TRACKER_BIN" ) > "$TRACKER_WORKDIR/tracker.log" 2>&1 &
        TRACKER_PID=$!
        log "local tracker started (pid $TRACKER_PID); its shared folder is empty: $(ls "$TRACKER_WORKDIR/shared" | wc -l) file(s)"
    elif [ "$SSH_OK" = "1" ]; then
        on_tracker "test -x '$TRACKER_DIR/tracker'" \
            || fail "no tracker program at $TRACKER_DIR/tracker on $TRACKER_SSH; copy/build the project there first (make -f makefile)"
        on_tracker "cd '$TRACKER_DIR' && (nohup setsid ./tracker > tracker.log 2>&1 < /dev/null &)" \
            && log "tracker started on $TRACKER_SSH (folder $TRACKER_DIR/shared)"
    else
        log "start the tracker on the tracker computer now (./tracker) -- waiting for it..."
    fi
    local i
    for i in $(seq 1 60); do
        sleep 1
        tracker_listening && { log "tracker server reachable on the tracker computer ($TRACKER_IP:$TRACKER_PORT)"; return 0; }
    done
    fail "the tracker server did not start on $TRACKER_IP:$TRACKER_PORT within 60 s"
}

show_tracker_files() {   # the .track files the tracker created on disk
    [ "$SSH_OK" = "1" ] || return 0
    echo "    --- tracker files created on $TRACKER_SSH ($TRACKER_DIR/shared):"
    on_tracker "cd '$TRACKER_DIR/shared' && for f in *.track; do echo \"    --- \$f\"; sed 's/^/    /' \"\$f\"; done" 2>/dev/null
}

wait_for_start() {   # hold the timeline until a key is pressed, so the tracker and the windows can be arranged first
    if [ ! -t 0 ]; then
        log "no terminal on standard input: starting immediately"
        return 0
    fi
    echo "    Tracker reachable on the tracker computer, peer folders ready."
    printf '    Press any key to start the demonstration (Peers 1-2 start at t=0)... '
    if read -r -s -n 1 2>/dev/null; then echo; else echo; fi   # a closed/EOF input starts as well
}

stage_run() {
    if [ ! -f "$PEER_ROOT/.prepared" ]; then
        log "no prepared peer folders found; running stage 1 first"
        stage_prepare
    else
        measure_shared_files   # stage 1 ran earlier (separate invocation)
    fi
    rm -f "$PEER_ROOT/.prepared"   # consumed: running again re-prepares (empty shared folders)

    check_tracker_ssh
    resolve_addresses
    write_peer_configs   # the network may have changed since stage 1 (a phone hotspot re-addresses machines)
    log "stage 2 (the demonstration): tracker on $TRACKER_IP:$TRACKER_PORT, peers on this computer ($PEER_IP)"
    ensure_tracker
    wait_for_start

    SECONDS=0
    start_live_view

    # ------------------------------------------------------------- t=0: batch 1 --
    start_peer 1 "createtracker $SMALL_FILE $SMALL_SIZE Small_demo_file $SMALL_MD5 $PEER_IP $BASE_PEER_PORT"
    start_peer 2 "createtracker $LARGE_FILE $LARGE_SIZE Large_demo_file $LARGE_MD5 $PEER_IP $((BASE_PEER_PORT + 1))"
    ( sleep 2; show_tracker_files ) &

    # ------------------------------------------------------------- t=0:30 etc. --
    local get_both=( "REQ LIST" "GET $SMALL_FILE.track" "GET $LARGE_FILE.track" )
    sleep "$BATCH2_DELAY"
    local n
    for n in 3 4 5 6 7 8; do start_peer "$n" "${get_both[@]}"; done

    sleep $((BATCH3_DELAY - BATCH2_DELAY))
    for n in 9 10 11 12 13; do start_peer "$n" "${get_both[@]}"; done

    # Peers 1-2 must terminate after peers 9-13 start (they print "PeerN terminated")
    log "terminating Peers 1-2; Peers 3-13 continue downloading from each other"
    kill -TERM "${PEER_PIDS[1]}" "${PEER_PIDS[2]}" 2>/dev/null

    # ------------------------------------------------------------------ results --
    log "waiting for Peers 3-13 to complete both downloads..."
    local deadline=$((SECONDS + 240)) done_count=0 d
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
    log "peers holding both files in their shared folders: $done_count/$((PEER_COUNT - 2))"
    log "Peer 13's shared folder:"
    ls -l "$PEER_ROOT/peer13/shared" | sed 's/^/        /'

    echo "======================================================================="
    echo "  MD5 of the original large file (Peer 2's shared folder):  $LARGE_MD5"
    echo "  MD5 of the large file downloaded by Peer 13:              $(md5sum "$PEER_ROOT/peer13/shared/$LARGE_FILE" 2>/dev/null | cut -d' ' -f1)"
    echo "  MD5 of the small file downloaded by Peer 13:              $(md5sum "$PEER_ROOT/peer13/shared/$SMALL_FILE" 2>/dev/null | cut -d' ' -f1)"
    echo "  MD5 of the original small file:                           $SMALL_MD5"
    echo "======================================================================="

    # leave peers running so their screens stay up; Ctrl-C here ends everything
    log "demo timeline complete; press Ctrl-C to stop all peers"
    wait
}

# ------------------------------------------------------------------ main --
case "${1:-all}" in
    prepare|1)      stage_prepare ;;
    run|2)          stage_run ;;
    all|"")         stage_prepare; echo; stage_run ;;
    *)              fail "usage: ./start_demo.sh [prepare|run]  (no argument: both stages)" ;;
esac
