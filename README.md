# CS 4390/5390 (Section 501) — Peer-to-Peer File Sharing Project

A BitTorrent-style peer-to-peer file sharing system: a central **tracker** server records which files
are shared and which peers hold which byte ranges, and **peers** download files from each other in
1 KB chunks over TCP, in parallel, and resume interrupted downloads.

## Requirements

* Linux (sockets, pthreads), `g++` with C++17 support, GNU `make`
* `md5sum` (only used by the demonstration script to display checksums)

No third-party libraries are needed: MD5 is implemented in `src/util/md5.cpp` following RFC 1321.

## Building

```
make -f makefile        # or simply: make
```

This produces

| Output | Contents |
|---|---|
| `./tracker` and `./sconfig` | the tracker server executable and its default configuration file |
| `peer1/`, `peer2/`, `peer3/` | one folder per simulated peer, each holding `peer`, `clientThreadConfig.cfg` and `serverThreadConfig.cfg` |
| `bin/tracker/tracker`, `bin/peer/peer` | the build results before they are copied to the folders above |

Other targets: `make build_all` (compile only), `make build_all_debug` (debug build with
`[DEBUG]` trace output), `make clean` (remove everything `make` created).

Run a program from its own folder, so that it finds its configuration files:
`./tracker` on the tracker machine, `./peer` in each `peerN` folder on the peer machine.

## Configuration files

Every hardcoded value (addresses, ports, folders, intervals) lives in these files; each machine keeps
its own copy.

`sconfig` (tracker server)
```
10101            # port the tracker listens on
./shared/        # folder in which the tracker stores its *.track files
900              # optional: seconds without an updatetracker before a peer is dropped (default 900 = 15 min)
```

`clientThreadConfig.cfg` (each peer)
```
10101            # port of the tracker server
127.0.0.1        # IP address of the tracker server (the tracker computer's address, not localhost, when the peers run on another machine)
900              # seconds between automatic updatetracker messages (15 minutes by default)
1                # optional: peer number used to label this peer's output ("Peer1: ..."); omit when testing by hand
0                # optional: artificial delay in milliseconds between two downloaded chunks (0 = full speed)
```

`serverThreadConfig.cfg` (each peer)
```
30101           # port this peer listens on for connections from other peers
./shared/       # this peer's shared folder: the files it shares and the files it downloads
```

## Manual testing

Start the tracker, then a peer, and type protocol commands at the peer's prompt (they are sent to the
tracker server exactly as typed; the tracker's replies are printed):

```
createtracker movie.avi 109283519 Ghost_and_the_Darkness,_DVD_Rip c68c2ee8bfca4e898b396e7a935a1d92 10.0.0.5 30101
REQ LIST
GET movie.avi.track
updatetracker movie.avi 0 2048 10.0.0.6 30102
exit
```

A peer that is given a `GET` for a tracker file verifies the tracker file's MD5, saves it in its cache
(`shared/<name>.track`) and starts downloading the file automatically from the listed peers, printing
`downloading <start> to <end> bytes of <file> from <ip> <port>` for every chunk it receives.
`exit` (or Ctrl-D) closes the peer.

## Final demonstration

`demo/start_demo.sh` runs the demonstration in two stages, the way the demonstration guidelines are laid out.
The tracker runs on one computer and all 13 peers on another; every value (addresses, timing, file sizes)
is in `demo/demo.cfg`. With `TRACKER_IP=auto` and `PEER_IP=auto` (the default) stage 1 picks the tracker computer's
address on the network both computers share (a phone hotspot or a LAN; `demo/pick_addresses.py`), or its
Tailscale address when there is no shared network, and writes it into every peer's configuration.

**Stage 1 — before your turn** (not part of the 5 minutes), on the peer computer:

```
./demo/start_demo.sh prepare
```

Builds the programs, shows the IP addresses of both computers, empties the tracker's folder, and recreates
`demo/peers/peerN/` with their configuration files: Peer 1 sharing only the small file, Peer 2 only the large
file, Peers 3-13 with empty shared folders. It also shows a configuration file, the MD5 command and the
original files' checksums, and (with `PEER_TERMINAL` set, e.g. `xterm -e`) opens one window per peer in
advance.

**Stage 2 — during the demo** (about 3 1/2 minutes):

```
./demo/start_demo.sh run
```

Makes sure the tracker is running on the tracker computer, prints "Press any key to start" (so you can show
the tracker's empty folder and start its program first), and with the key press starts Peers 1-2 at t=0 (`createtracker`),
shows the two `.track` files the tracker created, starts Peers 3-8 at t=30 s and Peers 9-13 at t=90 s
(`REQ LIST`, then `GET` for both files), terminates Peers 1-2, and finally lists Peer 13's shared folder
and compares the MD5 of its downloaded files with the originals. Ctrl-C stops the peers.

`demo.cfg` options for the tracker computer: `TRACKER_SSH` (e.g. `fedora-1`) lets stage 1 empty the
tracker's folder there over SSH and stage 2 start its tracker program when nothing is listening yet;
leave it empty to do both by hand on the tracker computer (stage 2 then waits until the tracker accepts
connections). `TRACKER_DIR` is the project folder on that computer.

Each peer's screen is written to `demo/peers/peerN/peer.log`. Stage 1 opens one terminal window per peer listed in
`SHOW_PEERS` in `demo.cfg` (default: Peers 1, 2, 5 and 13; `all` opens one per peer), each titled `Peer N` and
showing that peer's output as it grows; they close with Ctrl-C in the main terminal. `PEER_TERMINAL` selects the
terminal emulator (`auto` detects GNOME Terminal, Konsole, xterm, kitty or alacritty; `none` turns the windows
off, in which case show logs yourself with `tail -f demo/peers/peerN/peer.log`). With `LIVE_VIEW=1` the script's
own terminal also echoes every event line of every peer (`demo/live_view.py`; per-chunk lines stay in the log
files). Set
`START_LOCAL_TRACKER=1` to rehearse on a single machine. Running `./start_demo.sh` without an argument
performs both stages back to back.

## Design notes

* **Tracker** (`src/tracker`): a listening thread accepts connections and hands each one to a worker
  thread; a worker reads the peer's commands line by line (`createtracker`, `updatetracker`, `REQ LIST`,
  `GET`), answers according to the protocol format, and keeps the tracker files in its shared folder.
  Tracker files are read and written under one mutex shared by all workers. `updatetracker` refreshes
  the sender's entry (creating it for new peers) and drops peers that have not updated within the
  configured interval.
* **Peer** (`src/peer`): four kinds of threads per peer. (1) a server thread that serves chunks of the
  shared folder to other peers, enforcing the 1024-byte chunk limit (`<GET invalid>` otherwise);
  (2) a client thread that sends commands to the tracker and processes its replies, including the
  download that starts automatically when a tracker file arrives; (3) one download thread per peer
  listed in the tracker file, each fetching mutually exclusive segments (2048 bytes, requested in
  1024-byte chunks); (4) a timer thread that sends `updatetracker` for every shared file every
  `clientThreadConfig.cfg` interval and asks for fresh tracker files of incomplete downloads.
  The peer learns its own address from its tracker connection. Completed segments are appended to the
  shared file in order, so the file is always a valid prefix of the original; the tracker is told about
  the new prefix after every complete segment. Incomplete downloads keep their cached tracker file and
  part files (`<file>.part_<start>`) and resume from the first missing byte.
* After every completed segment the peer announces the part of the file it now holds with `updatetracker`.
  These announcements never block the download: they are sent without waiting (a pending announcement means
  the tracker link is busy, and the next one -- or the periodic refresh -- carries the newer information).
* Peer-to-peer chunk requests use `<GET filename start end>` (end exclusive) and are answered with the
  raw bytes, or `<GET fail>` / `<GET invalid>`; a request larger than 1024 bytes is refused.

### Assumptions made where the specification leaves room

* The tracker keeps each peer's connection open and handles every command sent on it, rather than
  closing the connection after every reply (manual testing and periodic updates are simpler this way).
* `FileMD5` in `<REP GET END FileMD5>` is the MD5 of the tracker file content sent, which the peer
  compares with the MD5 of the content it received (as the specification describes). A `GET` for a
  tracker file that does not exist is answered with `<GET fail>`, which the specification does not define.
* The peer's own IP address is obtained from its tracker connection (`getsockname`), so it never
  appears in a configuration file.
* The optional 4th/5th lines of `clientThreadConfig.cfg` and the optional 3rd line of `sconfig` extend
  the formats in the specification; the files work without them.

## Project layout

```
makefile, MF_*.mk          build files (MF_peer.mk / MF_tracker.mk / MF_testing.mk select what to build)
src/tracker/               tracker server
src/peer/                  peer program (client, chunk server, download/assembly)
src/util/                  networking, protocol (tracker files, commands), MD5 and string helpers
src/testing/               small test programs for the utility classes (make build_testing)
copy/                      default configuration files copied into the build folders
demo/                      final demonstration: demo.cfg and start_demo.sh
READMES/Proj Desc/         the course project description
```

## Attribution

* MD5 message-digest algorithm: RFC 1321 (R. Rivest, 1992), implemented in `src/util/md5.cpp`.
* Some utility routines (socket helpers, argument parsing) originated in the team's own experiments branch.

## Grading expectations (checklist kept from the course description)

By November 11th:
* A connection established between two machines, with a file requested and downloaded.
* A multi-threaded implementation and file transfer between the two machines.
* Manual testing of createtracker, updatetracker, REQ LIST and GET, typed by us.
  * For GET, the file may come from the tracker machine or from another machine that already holds it.
* A written report (15% of the grade)
  * 1 to 2 pages
  * What we have finished
  * What is left to be done
  * Each member's role in the project
  * Screenshots of the code "and the implementation"
  * Member names sorted by last name
  * Submitted on Canvas

By December 9th:
* A demonstration that runs along the following timeline:
  * Beginning:
    * Server, Peers #1-2 are started
    * No tracker files are present on the server at this point
    * Peer #1 shares a small file
    * Peer #2 shares a large file
    * Peers #1-2 each send "createtracker" signal and log it with their identity
  * 30 seconds:
    * Peers #3-8 are started, send "list" command
    * Peers #3-8 each "GET" both files, with each saving them into its own "shared" folder
  * 1 minute, 30 seconds:
    * Peers #9-13 are started, and repeat same process as Peers #3-8 did
    * Peers #3-8 are still serving
    * Peers #1-2 terminate, each printing a statement to signal this
* Large file must take at least 1 minute, 20 seconds to download
* All hardcoded values are stored in a dedicated config file, which is to be read by the starter script OR by each peer
* "Good coding style" ("adequate comments", "good indentation", 5% of the grade)
* "Proper documentation" ("installation guidelines", "code design document", 5% of the grade)
* "Clear/clean user interface design" (displays only necessary output on the screen/termina, 5% of the grade)
* Additional guidelines (-10% each missed)
  * Add sufficient comments in your code.
  * You must handle all errors.
  * A valid makefile, no compiled files (.out) in the submission
  * Port numbers and IP addresses must be stored in a configuration file.
    * Each machine must maintain its own configuration file.
  * The underlying TCP protocol messages format are to be strictly adhered to and file naming conventions and tracker file content formats must also be strictly adhered to.
  * Program must display on screen necessary events (e.g. “file x requested from y, z”, “File x download complete”.. so on).
  * External code, libraries, and packages cited with links
  * Each member's role in the project must be mentioned in reports.
    * Every group member must contribute (almost) equally.

By December 10th:
* A written report (with final implementation, 70% of the grade)
  * PDF Only, <= 5 pages
  * Margins up to 1 inch
  * 10 point font size
  * Member names sorted by last name
  * Each member's role
  * External code, libraries, and packages citations
  * Code design
  * Installation and usage guides
