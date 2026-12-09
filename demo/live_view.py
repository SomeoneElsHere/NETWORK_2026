#!/usr/bin/env python3
"""Live view for the demonstration: echoes every event line of the given log files
as it appears, leaving out the per-chunk "downloading" lines (they stay in the files).

Lines are assembled from whole lines only, so output written by many peers at the
same time is never shown as fragments. Files that do not exist yet are awaited.
"""
import os
import sys
import time

SKIP = b" downloading "   # per-chunk progress lines; everything else is an event
CHUNK = 65536
POLL_SECONDS = 0.2

files = sys.argv[1:]
pending = {name: b"" for name in files}     # bytes read but not yet forming a complete line
offsets = {name: 0 for name in files}      # read position per file

while True:
    for name in files:
        try:
            if offsets[name] == 0 and not os.path.exists(name):
                continue                  # not created yet; try again on the next pass
            with open(name, "rb") as log:
                log.seek(offsets[name])
                data = log.read(CHUNK)
            offsets[name] += len(data)
        except OSError:
            continue                       # e.g. the file was just removed and recreated
        if not data:
            continue
        pending[name] += data
        while b"\n" in pending[name]:
            line, pending[name] = pending[name].split(b"\n", 1)
            if SKIP not in line:
                sys.stdout.write(line.decode("utf-8", "replace") + "\n")
                sys.stdout.flush()
    time.sleep(POLL_SECONDS)
