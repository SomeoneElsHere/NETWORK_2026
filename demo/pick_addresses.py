#!/usr/bin/env python3
"""Chooses the addresses the demonstration uses when demo.cfg asks for "auto".

Prints shell assignments (TRACKER_IP=..., PEER_IP=...).

TRACKER_IP: the tracker computer's address in a network this computer shares with it
(a phone hotspot or a LAN -- direct traffic between the two computers is fastest there)
when there is one, otherwise its Tailscale address (100.64.0.0/10), otherwise its first
IPv4 address.
PEER_IP: this computer's address in the network of the chosen tracker address,
otherwise its Tailscale address, otherwise its first IPv4 address. (Peer-to-peer
connections stay on this computer either way; this is the address the peers announce.)
"""
import subprocess
import sys

TAILSCALE_BASE, TAILSCALE_BITS = (100 << 24) | (64 << 16), 10   # 100.64.0.0/10


def parse(address):
    """'a.b.c.d' or 'a.b.c.d/prefix' -> (address as int, prefix length)"""
    ip, _, prefix = address.partition("/")
    parts = [int(p) for p in ip.split(".")]
    return (parts[0] << 24) + (parts[1] << 16) + (parts[2] << 8) + parts[3], int(prefix) if prefix else 32


def dotted(address):
    return "%d.%d.%d.%d" % ((address >> 24) & 255, (address >> 16) & 255, (address >> 8) & 255, address & 255)


def is_ipv4(text):
    parts = text.split(".")
    return len(parts) == 4 and all(p.isdigit() and int(p) < 256 for p in parts)


def in_network(address, network, bits):
    mask = ((1 << bits) - 1) << (32 - bits) if bits else 0
    return (address & mask) == (network & mask)


def main():
    args = sys.argv[1:]
    tracker_ip = args[args.index("--tracker-ip") + 1] if "--tracker-ip" in args else "auto"
    tracker_addrs = args[args.index("--tracker-addrs") + 1].split() if "--tracker-addrs" in args else []

    # This computer's IPv4 addresses with their prefix lengths
    local = []
    listing = subprocess.run(["ip", "-4", "-o", "addr", "show", "scope", "global"], capture_output=True, text=True).stdout
    for line in listing.splitlines():
        fields = line.split()
        if "inet" in fields:
            local.append(parse(fields[fields.index("inet") + 1]))
    if not local:
        sys.exit("no global IPv4 address found on this computer")

    # The tracker computer's addresses (IPv4 only)
    tracker = [(parse(a)[0], a) for a in tracker_addrs if is_ipv4(a)]

    if tracker_ip != "auto":
        chosen = tracker_ip
    else:
        if not tracker:
            sys.exit("no IPv4 address known for the tracker computer (set TRACKER_IP in demo.cfg)")
        chosen = None
        for network, bits in local:                         # a network shared with this computer (hotspot / LAN)
            if chosen is None and bits < 32:
                for address, text in tracker:
                    if in_network(address, network, bits):
                        chosen = text
        if chosen is None:                                   # the tracker computer's Tailscale address
            for address, text in tracker:
                if in_network(address, TAILSCALE_BASE, TAILSCALE_BITS):
                    chosen = text
        if chosen is None:
            chosen = tracker[0][1]

    # This computer's address in the network of the chosen tracker address
    chosen_address = parse(chosen)[0]
    peer = None
    for address, bits in local:
        if bits < 32 and in_network(address, chosen_address, bits):
            peer = dotted(address)
    if peer is None:
        for address, bits in local:
            if in_network(address, TAILSCALE_BASE, TAILSCALE_BITS):
                peer = dotted(address)
    if peer is None:
        peer = dotted(local[0][0])

    print("TRACKER_IP=%s PEER_IP=%s" % (chosen, peer))


if __name__ == "__main__":
    main()
