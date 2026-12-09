#include "tracker_worker.hpp"

#include "tracker/tracker.hpp"
#include "util/networking/misc.hpp"
#include "util/networking/peer_manager.hpp"
#include "util/networking/peer_worker.hpp"
#include "util/protocol/commands.hpp"
#include "util/protocol/tracker_files.hpp"
#include "util/md5.hpp"
#include "util/misc.hpp"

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
#include <vector>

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
    string TrackerWorker::get_shared_filename(string filename) {
        string full_filename = filename;
        string shared_dir = this -> get_manager() -> shared_directory;
        if(!shared_dir.empty())
        {
            if(shared_dir[shared_dir.length() - 1] != '/')
                shared_dir += '/';
            full_filename = shared_dir + filename;
        }
        return full_filename;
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
                this -> handle_update_tracker(command.arguments);
                return true;
            }
        }

        // Command string did not start with a valid command
        return false;
    }

    ///
    void TrackerWorker::handle_req_list()
    {
        // TODO: Try to send as accumulated single string
        list<string> tracker_files = list_trackers(this -> get_manager() -> shared_directory);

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
        message = encapsulate(COMMAND_RESPONSE_PREFIX + "LIST END");
        send_string(this -> get_peer_socket_fd(), message);

        cout << ("Peer " + this -> get_peer_str() + " requested tracker file list.") << endl;
    }

    ///
    void TrackerWorker::handle_get_tracker(const string& filename)
    {
        bool tf_read_success = false;

        string tracker_filename = this -> get_shared_filename(filename + TrackerFile::FILE_EXTENSION);
        ifstream tf_str(tracker_filename);
        string tracker_file_content;
        string tracker_file_md5;

        if(tf_str.is_open())
        {
            TrackerFile tf_obj;
            if(TrackerFile::try_parse_from_stream(tf_str, &tf_obj))
            {
                ostringstream tf_out_str;
                if(tf_obj.try_write_to_stream(tf_out_str))
                {
                    tracker_file_content = tf_out_str.str();
                    tracker_file_md5 = md5_of_string(tracker_file_content);
                    tf_read_success = true;
                }
            }
            tf_str.close();
        }

        string status = tf_read_success ? "BEGIN" : "INVALID";

        // <REP GET BEGIN/INVALID>
        string message = encapsulate(COMMAND_RESPONSE_PREFIX + "GET " + status);
        ssize_t sent_bytes = send_string(this -> get_peer_socket_fd(), message);

        if(!tf_read_success || sent_bytes <= -1)
            return;

        // [Tracker file content]
        message = encapsulate(tracker_file_content);
        sent_bytes = send_string(this -> get_peer_socket_fd(), message);

        if(sent_bytes <= -1)
            return;

        // <REP GET END FileMD5>
        message = encapsulate(COMMAND_RESPONSE_PREFIX + COMMAND_GET + " END " + tracker_file_md5);
        sent_bytes = send_string(this -> get_peer_socket_fd(), message);

        if(sent_bytes <= -1)
            return;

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
        string tf_filename = this -> get_shared_filename(args[0] + TrackerFile::FILE_EXTENSION);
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

    ///
    void TrackerWorker::handle_update_tracker(const vector<string>& ut_args)
    {
        /* Adapted from Jankatay's proc_update function in worker.hpp */

        // sanitize
        if(ut_args.size() != 5) { // missing arguments
            _debug_print("Missing arguments");
            this -> send_result_string(COMMAND_TRACKER_UPDATE, COMMAND_RESULT_FAIL);
            return; // still the command was right, technically
        };
        
        // init and sanitize some more
        PeerInfo pinf;
        
        //string msg = (COMMAND_RESPONSE_PREFIX + ' ') + name + ' ';
        
        //pthread_mutex_lock();
        mutex guardian;
        guardian.lock();
          
        /* My code again */

        // Check if tracker file exists before trying to read it
        string tf_filename = this -> get_shared_filename(ut_args[0] + TrackerFile::FILE_EXTENSION);
        if(exists(tf_filename))
        {
            bool success = true;
            ifstream tf_str_in(tf_filename);
            TrackerFile tf_obj;
            if(!TrackerFile::try_parse_from_stream(tf_str_in, &tf_obj))
                success = false;
            tf_str_in.close();
            
            // Parse method requires that the first argument be first in the vector
            vector<string> args(ut_args);
            args.erase(args.begin());
            PeerInfo updated_peer;
            if(success && !try_parse_peer_from_ut_args(args, &updated_peer))
                success = false;
            
            if(success)
            {
                success = false;
                if(tf_obj.try_update_peer(updated_peer))
                    success = true;
                else if(tf_obj.try_add_peer(updated_peer))
                    success = true;
            }
            
            if(success)
            {
                ofstream tf_str_out(tf_filename);
                if(!tf_obj.try_write_to_stream(tf_str_out))
                    success = false;
                tf_str_out.close();
            }

            send_result_string(COMMAND_TRACKER_UPDATE, success ? COMMAND_RESULT_SUCCESS : COMMAND_RESULT_FAIL);
        }
        else
            send_result_string(COMMAND_TRACKER_UPDATE, COMMAND_RESULT_FILE_ERROR);
        
        guardian.unlock();
        //pthread_mutex_unlock(&worker_lock);
  
        //msg = encapsulate(msg);
        //send_string(sockfd, msg);
  
        // finish
        return;
    }
}