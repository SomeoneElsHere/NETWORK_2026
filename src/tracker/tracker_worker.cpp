#include "tracker_worker.hpp"

#include "tracker/tracker.hpp"
#include "util/networking/misc.hpp"
#include "util/networking/peer_manager.hpp"
#include "util/networking/peer_worker.hpp"
#include "util/protocol/commands.hpp"
#include "util/protocol/tracker_files.hpp"
#include "util/misc.hpp"
#include "util/strings.hpp"

// C++ Standard Library
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <netinet/in.h>
#include <string>

// Unix Specification
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

using namespace std;
using namespace std::filesystem;

using namespace peer_to_peer;

using TrackerWorker = peer_to_peer::TrackerPeerManager::TrackerWorker;

namespace peer_to_peer
{
    ///
    TrackerWorker::TrackerWorker(TrackerPeerManager* manager, int peer_fd, const sockaddr_in& peer_ipv4, bool close_fd_on_completion) :
        PeerWorker(
            manager,
            peer_fd,
            peer_ipv4,
            PeerWorker::DEFAULT_WORK_RATE,
            close_fd_on_completion,
            PeerWorker::DEFAULT_MESSAGE_BUFFER_SIZE
        ) {}

    ///
    TrackerWorker::~TrackerWorker() {}

    ///
    string TrackerWorker::get_peer_str()
    {
        if(this -> peer_str.empty())
            this -> peer_str += this -> peer_id.as_string();

        return this -> peer_str;
    }

    ///
    bool TrackerWorker::handle_received_message(const char* message_buffer, size_t message_len)
    {
        _debug_print("Received message: " + string(message_buffer));
            
        if(message_buffer[0] == CH_COMMAND_OPEN)
        {
            _debug_print("Received message may be in command format.");
            command_instance command_inst;

            // Received data is a command
            if(try_get_command(message_buffer, message_len, &command_inst))
            {
                // Command was formatted properly
                _debug_print("Command string: '" + command_inst.as_string() + "'.");
                if(!this -> try_handle_command(command_inst))
                {
                    // Command was not successfully handled
                    send_string(this -> get_peer_socket_fd(), "Command failed.");
                    _debug_print("The command was not successfully handled.");
                }
            }
            else
            {
                // Command was not formatted properly
                send_string(this -> get_peer_socket_fd(), "Improper format");
                _debug_print("Received message was improperly formatted as command.");
            }
        }
        else 
        {
            // Received data is part of a file
            send_string(this -> get_peer_socket_fd(), "Not a command.");
            _debug_print("Received message was not in command format.");
        }

        return true;
    }

    ///
    bool TrackerWorker::try_handle_command(const command_instance& command)
    {
        // Determine the name of the command to run
        size_t args_ind = 0;
        if(command.name == "REQ")
        {
            if(command.arguments.size() == 1 && command.arguments[0] == "LIST")
            {
                this -> handle_req_list();
                return true;
            }
        }
        else if(command.name == COMMAND_GET)
        {
            if(command.arguments.size() == 1)
            {
                this -> handle_get_tracker(command.arguments[0]);
                return true;
            }
        }
        else if(command.name == COMMAND_TRACKER_CREATE)
        {
            if(command.arguments.size() == 5 || command.arguments.size() == 6)
            {
                this -> handle_create_tracker(command.arguments);
                return true;
            }
        }
        else if(command.name == COMMAND_TRACKER_UPDATE)
        {
            if(command.arguments.size() == 5)
            {
                //this -> handle_update_tracker(arguments);
                //return true;
            }
        }

        // Command string did not start with a valid command
        return false;
    }

    ///
    void TrackerWorker::handle_req_list()
    {
        // TODO: Try to send as accumulated single string
        list<string> tracker_files = list_trackers(this -> shared_directory);

        // <REP LIST X>
        string message = encapsulate(COMMAND_RESPONSE_PREFIX + "LIST " + to_string(tracker_files.size()));
        send_string(this -> get_peer_socket_fd(), message);
        message.clear();

        // <# filename filesize fileMD5>
        int num = 1;
        for(string tracker_file : tracker_files)
        {
            message = encapsulate(to_string(num) + " " + tracker_file);
            send_string(this -> get_peer_socket_fd(), message);
            message.clear();
            num ++;
        }

        // <REP END>
        message = encapsulate(COMMAND_RESPONSE_PREFIX + "END");
        send_string(this -> get_peer_socket_fd(), message);

        cout << ("Peer " + this -> get_peer_str() + " requested tracker file list.") << endl;
    }

    ///
    void TrackerWorker::handle_get_tracker(const string& filename)
    {
        string message = encapsulate(COMMAND_RESPONSE_PREFIX + " GET BEGIN");

        //send_string(this -> peer_fd, "GET '" + filename + "' REQUESTED");
        //_debug_print("GET: '" + filename + "'");

        cout << ("Peer " + this -> get_peer_str() + " requested tracker file for '" + filename + "'.") << endl;
    }

    ///
    void TrackerWorker::send_result_string(const string& command_name, const string& result)
    {
        send_string(this -> get_peer_socket_fd(), encapsulate(command_name + " " + result));
    }

    ///
    void TrackerWorker::handle_create_tracker(const vector<string>& ct_args)
    {
        vector<string> args = ct_args;
        /* Adapted from Jankatay's proc_create function in worker.hpp */

        // get args
        if(args.size() == 5) args.emplace(args.begin() + 2, string(""));
        if(args.size() != 6) { // missing arguments
            _debug_print("Missing arguments");
            this -> send_result_string(COMMAND_TRACKER_CREATE, COMMAND_RESULT_FAIL);
            return; // still the command was right, technically
        };

        /* My code again */
        string tf_filename = args[0] + TrackerFile::FILE_EXTENSION;
        if(!this -> shared_directory.empty())
            tf_filename = this -> shared_directory + "/" + tf_filename;
        if(exists(tf_filename))
        {
            _debug_print("File already exists");
            this -> send_result_string(COMMAND_TRACKER_CREATE, COMMAND_RESULT_FILE_ERROR);
            return;
        }

        TrackerFile tf_obj;
        if(TrackerFile::try_parse_from_ct_args(args, &tf_obj))
        {
            bool success = false;

            /* Jankatay came up with the idea to use a mutex here */
            mutex guardian;
            guardian.lock();

            ofstream tf_str(tf_filename);
            if(tf_obj.try_write_to_stream(tf_str))
            {
                this -> send_result_string(COMMAND_TRACKER_CREATE, COMMAND_RESULT_SUCCESS);
                success = true;
            }
            tf_str.close();

            guardian.unlock();

            if(success)
                return;
        }
        
        this -> send_result_string(COMMAND_TRACKER_CREATE, COMMAND_RESULT_FAIL);
        return;
    }
}