#include "peer.hpp"

#include "util/networking/misc.hpp"
#include "util/protocol/commands.hpp"
#include "util/core.hpp"
#include "util/misc.hpp"
#include "util/strings.hpp"

// C++ Standard Library
#include <iostream>

// Unix Specification
#include <unistd.h>

using namespace std;
using namespace peer_to_peer::peer;

namespace peer_to_peer
{
    ///
    Peer::Peer() :
        tracker_socket_fd(-1),
        tracker_listener(nullptr),
        killswitch(false),
        actively_listening(false),
        downloader(nullptr)
    {   
        this -> client_config = PeerClientConfig{
            peer_identity(INADDR_ANY, TRACKER_PORT).as_socket_address(),
            1
        };
    }
    
    ///
    Peer::Peer(PeerClientConfig clientConfig) :
        client_config(clientConfig),
        tracker_socket_fd(-1),
        tracker_listener(nullptr),
        killswitch(false),
        actively_listening(false),
        downloader(nullptr)
    {}

    ///
    Peer::~Peer()
    {
        this -> close_peer();
    }

    constexpr int MAX_MSG_SIZE = 255;

    ///
    void Peer::listen_to_tracker()
    {   
        _debug_print("Tracker listening thread started.");
        this -> actively_listening = true;

        char buf[MAX_MSG_SIZE];
        bool terminated = false;
        while(!(this -> killswitch.load()) && !terminated)
        {
            this_thread::sleep_for(TRACKER_LISTEN_DELAY);

            string received_str;
            int error_code;
            receive_op_result str_result = try_receive_string(this -> tracker_socket_fd, buf, MAX_MSG_SIZE, &received_str)
                                            .store_errno_at(&error_code);
            if(str_result.returned_value == receive_result::NO_BYTES)
            {
                _debug_print("Connection suddenly terminated.");
                break;
            }
            else if(str_result.returned_value == receive_result::ERROR)
            {
                _debug_print("Connection suddenly terminated with error code '" + to_string(error_code) + "'.");
                break;
            }

            string full_message = string(buf);
            if(decapsulate(full_message))
            {
                cout << (CH_COMMAND_OPEN + full_message + CH_COMMAND_CLOSE + '\n');

                vector<string> resp_args = str_split(full_message);
                if(!resp_args.empty() && resp_args[0] == COMMAND_RESPONSE_PREFIX)
                {
                    // LIST Response
                    if(resp_args[1] == "LIST")
                    {
                        int tf_count = stoi(resp_args[2]);
                        _debug_print("Will receive " + resp_args[2] + " tracker files.");

                        // <# filename filesize fileMD5>
                        while(tf_count > 0)
                        {
                            str_result = try_receive_string(this -> tracker_socket_fd, buf, MAX_MSG_SIZE, &received_str);
                            if(str_result.returned_value != receive_result::SUCCESS)
                            {
                                _debug_print("Connection suddenly terminated in the middle of list request.");
                                terminated = true;
                                break;
                            }

                            cout << full_message;
                        }

                        // <REP LIST END>
                        if(!terminated)
                        {
                            str_result = try_receive_string(this -> tracker_socket_fd, buf, MAX_MSG_SIZE, &received_str);
                            if(str_result.returned_value != receive_result::SUCCESS)
                            {
                                _debug_print("Connection suddenly terminated in the middle of list request.");
                                terminated = true;
                            }
                            else if(!decapsulate(full_message))
                            {
                                _debug_print("Not encapsulated.");
                                terminated = true;
                            }
                            else if(full_message != (COMMAND_RESPONSE_PREFIX + "LIST END"))
                            {
                                _debug_print("Final list item incorrect.");
                                terminated = true;
                            }
                        }
                        
                    }
                    // GET Response
                    else if(resp_args[1] == COMMAND_GET)
                    {

                    }
                }
                else if(resp_args[0] == "createtracker" || resp_args[1] == "updatetracker")
                {
                    // Nothing to do.
                }
            }
            else
            {
                _debug_print("Received text '" + string(buf) + "'.");
            }
        }

        if(this -> killswitch.load())
            _debug_print("Killswitch was activated.");

        this -> actively_listening = false;
        _debug_print("Tracker listening thread stopped.");
    }

    ///
    bool Peer::is_listening() { return this -> actively_listening; }

    ///
    op_result Peer::try_init_socket()
    {
        if(this -> tracker_socket_fd >= 0)
            return op_result::failure_no_error;
    
        tracker_socket_fd = socket(
            AF_INET,
            SOCK_STREAM,
            0
        );
    
        return op_result::from_boolean(tracker_socket_fd >= 0);
    }

    ///
    op_result Peer::try_connect()
    {
        if(this -> tracker_socket_fd < 0)
            return op_result::failure_no_error;
    
        sockaddr* tracker_socket_addr = (sockaddr*)(&this -> client_config.tracker_addr);
    
        op_result result = op_result::from_returned_int(connect(
            this -> tracker_socket_fd,
            tracker_socket_addr,
            sizeof(this -> client_config.tracker_addr)
        ));
    
        if(result)
        {
            this -> tracker_listener = new thread(&Peer::listen_to_tracker, this);
            this -> tracker_listener -> detach();
            _debug_print("Tracker listener thread started.");
        }
        return result;
    }

    ///
    op_result Peer::try_send_to_tracker(std::string message, int len)
    {
        if(this -> tracker_socket_fd < 0)
            return op_result::failure_no_error;
    
        ssize_t sentBytes = send_string(
            this -> tracker_socket_fd, 
            message
        );
    
        return op_result::from_boolean(sentBytes > -1);
    }

    ///
    void Peer::close_peer()
    {
        // Wait for peer listening thread to close
        if(this -> tracker_listener != nullptr)
        {  
            this -> killswitch.store(true);
            _debug_print("Closing tracker server connection...");
            wait_and_dispose_thread(this -> tracker_listener);
            this -> killswitch.store(false);

            _debug_print("Connection to tracking server closed.");
        }

        // Close peer socket
        if(this -> tracker_socket_fd < 0)
        {
            _debug_print("Closing socket...");
            close(this -> tracker_socket_fd);
            this -> tracker_socket_fd = -1;
            _debug_print("Socket closed.");
        }

        // Close file downloader
        if(this -> downloader != nullptr)
        {
            delete this -> downloader;
        }
    }
}