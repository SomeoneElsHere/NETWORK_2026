#include "peer/config.hpp"
#include "peer/peer.hpp"
#include "util/core.hpp"
#include "util/protocol/commands.hpp"

#include <iostream>

using namespace std;
using namespace peer_to_peer;
using namespace peer_to_peer::peer;

const string commandstr_exit = "exit";

int main()
{
    optional<PeerClientConfig> clientConfig = try_parse_peer_client_config("./clientThreadConfig.cfg");
    if(!clientConfig.has_value())
    {
        cout << "The specified clientThreadConfig file could not be read. Does it exist, and is it formatted properly?" << endl;
        return 1;
    }

    optional<PeerServerConfig> serverConfig = try_parse_peer_server_config("./serverThreadConfig.cfg");
    if(!serverConfig.has_value())
    {
        cout << "The specified serverThreadConfig file could not be read. Does it exist, and is it formatted properly?" << endl;
        return 1;
    }

    op_result result;
    Peer peer(clientConfig.value(), serverConfig.value());

    cout << "Attempting to open the socket..." << endl;
    ;
    if(!(result = peer.try_init_socket()))
    {
        cout << "Could not open a socket for connection. Error code: " << result.error_code << endl;
        return 2;
    }
    
    cout << "Attempting to establish a connection..." << endl;
    if(!(result = peer.try_connect()))
    {
        cout << "Connection could not be successfully established. Error code: " << result.error_code << endl;
        return 3;
    }

    cout << "Connection successfully established." << endl;

    cout << "Attempting to start listening for peers..." << endl;

    if(!(result = peer.listen_for_peers()))
    {
        cout << "Peer listening could not start." << endl;
        return 4;
    }

    string message;
    do {
        message.clear();
        getline(cin, message);
        if(message == commandstr_exit)
            break;

        try
        {
            result = peer.try_send_to_tracker(encapsulate(message), message.length() + 1);
            if(!result)
                cout << "Message failed to send. Error code: " << result.error_code << endl;
        }
        catch (...) {
            result.succeeded = false;
            result.error_code = 0;
            cout << "An exception was thrown while trying to send message." << endl;
        }
    }
    while(result.succeeded);

    peer.close_peer();

    return 0;
}