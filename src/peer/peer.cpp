#include "peer.hpp"

#include "peer/config.hpp"
#include "peer/file_downloader.hpp"
#include "peer/file_uploader.hpp"
#include "tracker/tracker_worker.hpp"
#include "util/md5.hpp"
#include "util/networking/misc.hpp"
#include "util/protocol/commands.hpp"
#include "util/core.hpp"
#include "util/misc.hpp"
#include "util/protocol/tracker_files.hpp"
#include "util/strings.hpp"

// C++ Standard Library
#include <iostream>

// Unix Specification
#include <thread>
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
        downloader(nullptr),
        uploader(nullptr)
    {   
        this -> client_config = PeerClientConfig{
            peer_identity(INADDR_ANY, TRACKER_PORT).as_socket_address(),
            1
        };
    }
    
    ///
    Peer::Peer(PeerClientConfig clientConfig, PeerServerConfig serverConfig) :
        client_config(clientConfig),
        server_config(serverConfig),
        tracker_socket_fd(-1),
        tracker_listener(nullptr),
        killswitch(false),
        actively_listening(false),
        downloader(nullptr),
        uploader(nullptr)
    {}

    ///
    Peer::~Peer()
    {
        this -> close_peer();
    }

    constexpr int MAX_MSG_SIZE = 1024;

    void Peer::handle_messages(peer_msg_state& state, bool& terminated)
    {
        string message;
        command_instance cmd_inst;
        receive_op_result str_result;
        int vary_result;

        // TODO: Write struct that tracks command response state so that deferred messages continue where the last one left off

        while(state.msg_queue.has_message())
        {
            message = string();

            if(state.mode.has_value())
            {
                // <REQ LIST X>
                if(state.mode == COMMAND_REQ_LIST)
                {
                    vary_result = state.msg_queue.try_dequeue_command(&cmd_inst);
                    if(vary_result <= 0)
                    {
                        _debug_print("Where item?");
                        terminated = true;
                        break;
                    }

                    // <REP LIST END>
                    if(cmd_inst.name == "REP" && cmd_inst.arguments.size() == 2)
                    {
                        if(cmd_inst.arguments[0] == "LIST" && cmd_inst.arguments[1] == "END")
                        {
                            if(state.mode_step != state.mode_stepcount)
                            {
                                _debug_print("Not enough tracker items.");
                                terminated = true;
                                break;
                            }
                            else
                                cout << cmd_inst.as_string() << endl;

                            state.reset();
                        }
                    }
                    // <# filename filesize md5>
                    else if(cmd_inst.arguments.size() == 3)
                    {
                        cout << cmd_inst.as_string() << endl;
                        state.next_step();
                    }
                }
                // <REP GET BEGIN>
                else if(state.mode == COMMAND_GET)
                {
                    vary_result = state.msg_queue.try_dequeue_message(&message);
                    if(vary_result <= 0)
                    {
                        _debug_print("Where tracker data?");
                        terminated = true;
                        break;
                    }

                    bool is_end = false;

                    // <...tracker file...>
                    if(state.mode_step == 0)
                    {
                        string tf_contents = message;
                        message = string();
                        cout << encapsulate(tf_contents);
                        istringstream tf_str(tf_contents);
                        TrackerFile tf_obj;
                        if(!TrackerFile::try_parse_from_stream(tf_str, &tf_obj))
                        {
                            _debug_print("Tracker file could not be parsed.");
                            terminated = true;
                            break;
                        }
                        state.content = tf_contents;
                        state.tf_info = tf_obj;
                        state.next_step();
                    }
                    // <REP GET END tracker_md5>
                    else if(try_get_command((CH_COMMAND_OPEN + message + CH_COMMAND_CLOSE).c_str(), message.length() + 2, &cmd_inst))
                    {
                        if(!(cmd_inst.name == "REP" && 
                            cmd_inst.arguments.size() == 3 &&
                            cmd_inst.arguments[0] == COMMAND_GET &&
                            cmd_inst.arguments[1] == "END" &&
                            valid_md5(cmd_inst.arguments[2])))
                        {
                            _debug_print("Invalid GET END format.");
                            terminated = true;
                            break;
                        }

                        string tf_md5 = md5_of_string(state.content);
                        state.content = string();
                        if(tf_md5 != cmd_inst.arguments[2])
                        {
                            _debug_print("MD5 hashes don't match. (Expected '" + cmd_inst.arguments[3] + "', but actual hash was '" + tf_md5 + "'.");
                            terminated = true;
                            break;
                        }

                        // Cache tracker file ASAP
                        ofstream tf_out_str(state.tf_info.value().get_tracker_filename(nullopt));
                        if(!tf_out_str.is_open())
                        {
                            _debug_print("Could not open cached tracker file for writing.");
                            terminated = true;
                        }
                        else if(!state.tf_info.value().try_write_to_stream(tf_out_str))
                        {
                            _debug_print("Could not write cached tracker file.");
                            terminated = true;
                            tf_out_str.close();
                        }
                        else
                        {
                            tf_out_str.close();

                            this -> downloader = new MTFileDownloader(state.tf_info.value(), this -> server_config.shared_directory);
                            if(!this -> downloader -> start_download())
                            {
                                delete this -> downloader;
                            }
                            else
                            {
                                _debug_print("Begin file assembly!");

                                while(this -> downloader ->peer_manager -> get_worker_count() > 0)
                                {
                                    this_thread::sleep_for(5ms);
                                }
                            }

                            delete this -> downloader;
                        }
                    }
                    else
                    {
                        _debug_print("Unexpected command.");
                        terminated = true;
                        break;
                    }
                }
            }
            else
            {
                vary_result = state.msg_queue.try_dequeue_command(&cmd_inst);
                if(vary_result <= 0)
                {
                    _debug_print("Where command?");
                    terminated = true;
                    break;
                }
                
                _debug_print(cmd_inst.as_string());

                bool invalid_command = true;
                
                if(cmd_inst.name == "REP" && cmd_inst.arguments.size() == 2)
                {
                    // <REP LIST X>
                    if(cmd_inst.arguments[0] == "LIST")
                    {
                        state.mode = COMMAND_REQ_LIST;
                        state.mode_stepcount = stoi(cmd_inst.arguments[1]);
                        invalid_command = false;
                    }
                    // <REP GET BEGIN>
                    else if(cmd_inst.arguments[0] == COMMAND_GET && cmd_inst.arguments[1] == "BEGIN")
                    {
                        state.mode = COMMAND_GET;
                        state.mode_stepcount = 2;
                        invalid_command = false;
                    }
                    
                }
                // <createtracker xxxx> / <updatetracker xxxx>
                else if(cmd_inst.arguments.size() == 1 && 
                    (cmd_inst.name == COMMAND_TRACKER_UPDATE || 
                     cmd_inst.name == COMMAND_TRACKER_CREATE))
                {
                    cout << cmd_inst.as_string() << endl;
                    invalid_command = false;
                }
                
                if(invalid_command)
                {
                    _debug_print("Invalid command.");
                    terminated = true;
                    break;
                }
            }

            //vector<string> resp_args;
            //if(str_to_args(message, resp_args) && !resp_args.empty() && resp_args[0] == "REP")
            //{
            //    // LIST Response
            //    if(resp_args[1] == "LIST")
            //    {
            //        int tf_count = stoi(resp_args[2]);
            //        _debug_print("Will receive " + resp_args[2] + " tracker files.");
//
            //        
            //        while(tf_count > 0)
            //        {
            //            if(!msg_queue.try_dequeue_message(&message))
            //            {
            //                state = true;
            //                //_debug_print("Connection suddenly terminated in the middle of list request.");
            //                //terminated = true;
            //                break;
            //            }
            //            
            //            cout << encapsulate(message);
            //            // Anything else to do after receiving a tracker file listing?
            //        }
//
            //        // <REP LIST END>
            //        if(!terminated)
            //        {
            //            if(!msg_queue.try_dequeue_message(&message))
            //            {
            //                state = true;
            //                //_debug_print("Connection suddenly terminated in the middle of list request.");
            //                //terminated = true;
            //            }
            //            //else if(!decapsulate(full_message))
            //            //{
            //            //    _debug_print("Not encapsulated.");
            //            //    terminated = true;
            //            //}
            //            else if(message != (COMMAND_RESPONSE_PREFIX + "LIST END"))
            //            {
            //                _debug_print("Final list item incorrect.");
            //                terminated = true;
            //            }
            //        }
//
            //    }
            //    // GET Response
            //    else if(resp_args[1] == COMMAND_GET)
            //    {
            //        if(resp_args[2] != "BEGIN")
            //        {
            //            _debug_print("Not a BEGIN.");
            //            terminated = true;
            //        }
            //        else if(!msg_queue.try_dequeue_message(&message))
            //            state = true;
            //        else
            //        {
            //            string tf_contents = message;
            //            message = string();
            //            cout << encapsulate(tf_contents);
            //            istringstream tf_str(tf_contents);
            //            TrackerFile tf_obj;
            //            if(!TrackerFile::try_parse_from_stream(tf_str, &tf_obj))
            //            {
            //                _debug_print("Tracker file could not be parsed.");
            //                terminated = true;
            //            }
//
            //            if(msg_queue.try_dequeue_message(&message))
            //            {
            //                if(!str_to_args(message, resp_args) || resp_args.size() != 4)
            //                {
            //                    _debug_print("Invalid END arguments.");
            //                    terminated = true;
            //                }
            //                else if(resp_args[0] != "REP" || resp_args[1] != "GET" || resp_args[2] != "END")
            //                {
            //                    _debug_print("Response must begin with 'REP GET END'");
            //                    terminated = true;
            //                }
//
            //                cout << encapsulate(message);
//
            //                string tf_md5 = md5_of_string(tf_contents);
            //                if(tf_md5 != resp_args[3])
            //                {
            //                    _debug_print("MD5 hashes don't match. (Expected '" + resp_args[3] + "', but actual hash was '" + tf_md5 + "'.");
            //                    terminated = true;
            //                }
//
            //                // Cache tracker file ASAP
            //                ofstream tf_out_str(tf_obj.get_tracker_filename(nullopt));
            //                if(!tf_out_str.is_open())
            //                {
            //                    _debug_print("Could not open cached tracker file for writing.");
            //                    terminated = true;
            //                }
            //                else if(!tf_obj.try_write_to_stream(tf_out_str))
            //                {
            //                    _debug_print("Could not write cached tracker file.");
            //                    terminated = true;
            //                    tf_out_str.close();
            //                }
            //                else
            //                {
            //                    tf_out_str.close();
//
            //                    this -> downloader = new MTFileDownloader(tf_obj, this -> server_config.shared_directory);
            //                    if(!this -> downloader -> start_download())
            //                    {
            //                        delete this -> downloader;
            //                    }
//
            //                    _debug_print("Begin file assembly!");
//
            //                    while(this -> downloader->peer_manager -> get_worker_count() > 0)
            //                    {
            //                        this_thread::sleep_for(5ms);
            //                    }
//
            //                    delete this -> downloader;
            //                }
            //            }
            //            else
            //                state = true;
            //        }
            //    }
            //}
            //else if(resp_args[0] == "createtracker" || resp_args[1] == "updatetracker")
            //{
            //    // Nothing to do.
            //}
        }
    }

    ///
    void Peer::listen_to_tracker()
    {   
        _debug_print("Tracker listening thread started.");
        this -> actively_listening = true;

        char buf[MAX_MSG_SIZE];
        peer_msg_state pms = peer_msg_state{EncapsulatedMessageQueue(), false, nullopt, 0, -1, nullopt};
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
            else
            {
                pms.msg_queue.parse_raw_string(received_str.c_str(), received_str.length());
            }

            handle_messages(pms, terminated);
            
            //string full_message = string(buf);
            //if(decapsulate(full_message))
            //{
            //    
            //}
            //else
            //{
            //    _debug_print("Received text '" + string(buf) + "'.");
            //}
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
    
    void error_handler(int error_code, bool fatal) {}

    ///
    op_result Peer::listen_for_peers()
    {
        if(this -> uploader != nullptr)
            return op_result::success;

        // Shared directory must exist
        if(exists(this -> server_config.shared_directory))
        {
            if(!is_directory(this -> server_config.shared_directory))
            {
                _debug_print("An entry for '"+ this -> server_config.shared_directory +"' exists, but it is not a directory.");
                return op_result::failure_no_error;
            }
        }
        else {
            _debug_print("'" + this -> server_config.shared_directory + "' does not exist. Attempting to create it...");
            if(!create_directory(this -> server_config.shared_directory))
            {
                _debug_print("Failed to create directory.");
                return op_result::failure_no_error;
            }
        }

        this -> uploader = new MTUploadPeerManager(this -> server_config.shared_directory);
        this -> uploader->start_managing();
        if(!this -> uploader -> try_listen_for_peers(this -> server_config.port, &error_handler))
        {
            this -> uploader -> stop_listening();
            delete this -> uploader;
            return op_result::failure_no_error;
        }

        return op_result::success;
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
            this -> downloader = nullptr;
        }

        // Close file uploader
        if(this -> uploader != nullptr)
        {
            delete this -> uploader;
            this -> uploader = nullptr;
        }
    }
}