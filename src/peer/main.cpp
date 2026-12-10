#include "peer/config.hpp"
#include "peer/peer.hpp"
#include "util/networking/misc.hpp"

#include <csignal>
#include <cstring>
#include <iostream>

using namespace std;
using namespace peer_to_peer;
using namespace peer_to_peer::peer;

const string commandstr_exit = "exit";

/// Set by the SIGINT/SIGTERM handler so the program can terminate gracefully
static volatile sig_atomic_t g_termination_signaled = 0;

/// Signals the main loop to terminate the program gracefully
void handle_termination_signal(int signal_number)
{
    g_termination_signaled = 1;
}

/// Startup: parse configs -> start the file-sharing server (if serverThreadConfig.cfg exists)
/// -> connect to tracker -> resume incomplete downloads -> start periodic updatetracker.
/// Typed commands are wrapped in < > before being sent to the tracker server.
int main()
{
    optional<PeerClientConfig> clientConfig = try_parse_peer_client_config("./clientThreadConfig.cfg");
    if(!clientConfig.has_value())
    {
        cout << "The specified clientThreadConfig file could not be read. Does it exist, and is it formatted properly?" << endl;
        return 1;
    }

    int error_code = 0;
    Peer peer(clientConfig.value());

    // Print commands with this peer's identity in demonstration mode (e.g. "Peer1: createtracker ...").
    // Progress and status messages are only shown outside demonstration mode, where the
    // screen is to show nothing but the events the demonstration lists (errors are always shown)
    const bool demo = peer.demo_mode();

    // The server thread (serving file chunks to other peers) is configured by
    // serverThreadConfig.cfg; without it the peer runs as a client only
    optional<PeerServerConfig> serverConfig = try_parse_peer_server_config("./serverThreadConfig.cfg");
    if(serverConfig.has_value())
    {
        peer.set_server_config(serverConfig.value());
        if(!peer.try_start_server(&error_code))
        {
            cout << "Could not start this peer's server thread. Error code: " << error_code << endl;
            return 2;
        }
        if(!demo)
            cout << "Listening for peers on port " << serverConfig -> port
                 << "; sharing folder \"" << serverConfig -> shared_directory << "\"." << endl;
    }
    else if(!demo)
        cout << "No serverThreadConfig.cfg found; running without sharing files to other peers." << endl;

    if(!peer.try_init_socket(&error_code))
    {
        cout << "Could not open a socket for connection. Error code: " << error_code << endl;
        return 2;
    }

    if(!peer.try_connect(&error_code))
    {
        cout << "Connection could not be successfully established. Error code: " << error_code << endl;
        return 3;
    }

    if(!demo)
        cout << "Connected to the tracker server at " << ip_addr_str(clientConfig -> tracker_addr)
             << ':' << ntohs(clientConfig -> tracker_addr.sin_port) << '.' << endl;

    // Arrange for SIGINT/SIGTERM to terminate the peer gracefully ("PeerN terminated" in demonstration mode)
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_termination_signal;
    sa.sa_flags = 0; // no SA_RESTART, so a signal interrupts the blocked input read
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);

    // Incomplete downloads from a previous run resume first (per the specification),
    // then the periodic updatetracker thread keeps the tracker's records fresh
    peer.resume_incomplete();
    peer.start_update_timer();

    if(!demo)
        cout << "Type a command (e.g. \"REQ LIST\", \"GET file.txt.track\", \"createtracker ...\") or \"exit\" to quit." << endl;

    string message;
    while(true)
    {
        // The end of input (Ctrl-D) or a termination signal ends the peer. An empty line is
        // merely skipped, so a stray press of Enter cannot close the peer while commands are typed by hand
        if(!getline(cin, message) || g_termination_signaled)
            break;
        if(message == commandstr_exit)
            break;
        if(message.find_first_not_of(" \t\r") == string::npos)
            continue;

        // In demonstration mode each command is printed together with this peer's identity
        if(demo)
            cout << "Peer" << peer.peer_id() << ": " << message << endl;

        // Commands are typed without the angle brackets required by the TCP
        // protocol; wrap them here so the protocol message format
        // ("<command args>\n") is strictly adhered to on the wire
        if(message.front() != '<')
            message = "<" + message + ">\n";

        try
        {
            int error_code = 0;
            if(!peer.try_send_to_tracker(message, message.length(), &error_code))
                cout << "Message failed to send. Error code: " << error_code << endl;
        }
        catch (...) {
            cout << "An exception was thrown while trying to send message." << endl;
        }
    }

    peer.close_peer();

    // Specification: a terminating peer prints a statement signaling its termination
    if(demo)
        cout << "Peer" << peer.peer_id() << " terminated" << endl;
    else
        cout << "Connection to tracker closed." << endl;

    return 0;
}
