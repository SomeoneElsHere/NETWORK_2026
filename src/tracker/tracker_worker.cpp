#include "tracker_worker.hpp"

#include "tracker/tracker.hpp"
#include "util/networking/misc.hpp"
#include "util/networking/peer_manager.hpp"
#include "util/networking/peer_worker.hpp"
#include "util/protocol/commands.hpp"
#include "util/protocol/tracker_files.hpp"
#include "util/md5.hpp"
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

/// Mutex shared by all tracker workers, used to keep tracker file reads/writes consistent
static mutex g_tracker_file_mutex;

namespace peer_to_peer
{
    ///
    TrackerWorker::TrackerWorker(TrackerPeerManager* manager, int peer_fd, const sockaddr_in& peer_ipv4, int dead_peer_timeout, bool close_fd_on_completion) :
        PeerWorker(
            manager,
            peer_fd,
            peer_ipv4,
            PeerWorker::DEFAULT_WORK_RATE,
            close_fd_on_completion
        ),
        shared_directory(manager -> shared_directory),
        dead_peer_timeout(dead_peer_timeout)
    {
        // The work thread is started only now that this worker is fully constructed
        this -> start_work();
    }

    ///
    TrackerWorker::~TrackerWorker() {}

    ///
    string TrackerWorker::get_peer_str()
    {
        if(this -> peer_str.empty())
            this -> peer_str += this -> peer_address + ':' + to_string(this -> peer_port);

        return this -> peer_str;
    }

    ///
    bool TrackerWorker::handle_received_message(const char* message_buffer, size_t message_len)
    {
        // TCP is a byte stream: several protocol lines may arrive coalesced in one
        // segment, and one line may be split across several segments. Accumulate
        // bytes and process each complete line once its newline arrives.
        this -> pending_data += string(message_buffer, message_len);

        size_t line_end;
        while((line_end = this -> pending_data.find('\n')) != string::npos)
        {
            string line = this -> pending_data.substr(0, line_end + 1);
            this -> pending_data.erase(0, line_end + 1);

            _debug_print("Received message: " + line);

            if(line[0] != CH_COMMAND_OPEN)
            {
                // Received data is not a command
                send_string(this -> get_peer_socket_fd(), "Not a command.");
                _debug_print("Received message was not in command format.");
                continue;
            }

            string command_str;
            // Received data is a command
            if(try_get_command_str(line.c_str(), line.length(), &command_str))
            {
                // Command was formatted properly
                _debug_print("Command string: '" + command_str + "'.");
                if(!this -> try_handle_command(command_str))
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

        return true;
    }

    ///
    bool TrackerWorker::try_handle_command(const string& command_str)
    {
        // Determine the name of the command to run
        size_t args_ind = 0;
        switch(command_str[0])
        {
            case CMDCH_REQ_LIST:
                if(command_compare(command_str, COMMAND_REQ_LIST, nullptr))
                {
                    this -> handle_req_list();
                    return true;
                }
                break;
            case CMDCH_GET:
                if(command_compare(command_str, COMMAND_GET, &args_ind))
                {
                    this -> handle_get_tracker(command_str.substr(args_ind));
                    return true;
                }
                break;
            case CMDCH_TRACKER_CREATE:
                if(command_compare(command_str, COMMAND_TRACKER_CREATE, &args_ind))
                {
                    vector<string> arguments;
                    if(str_to_args(command_str.substr(args_ind), arguments))
                    {
                        this -> handle_create_tracker(arguments);
                        return true;
                    }
                }
                break;
            case CMDCH_TRACKER_UPDATE:
                if(command_compare(command_str, COMMAND_TRACKER_UPDATE, &args_ind))
                {
                    vector<string> arguments;
                    if(str_to_args(command_str.substr(args_ind), arguments))
                    {
                        this -> handle_update_tracker(arguments);
                        return true;
                    }
                }
                break;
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

        // <REP LIST END> (the specification's terminator for the LIST reply block)
        message = encapsulate(COMMAND_RESPONSE_PREFIX + "LIST END");
        send_string(this -> get_peer_socket_fd(), message);

        cout << ("Peer " + this -> get_peer_str() + " requested tracker file list.") << endl;
    }

    ///
    void TrackerWorker::handle_get_tracker(const string& filename)
    {
        // The specification's message is "<GET filename.track>"; accept the
        // requested filename with or without the .track extension
        if(!is_plain_filename(filename))
        {
            // A name with directory parts could reach outside the shared folder; it is refused
            send_string(this -> get_peer_socket_fd(), encapsulate("GET " + COMMAND_RESULT_FAIL));
            cout << "Peer " + this -> get_peer_str() + " requested a tracker file with an invalid name '" + filename + "'." << endl;
            return;
        }
        string tracker_name = filename;
        const string& ext = TrackerFile::FILE_EXTENSION;
        if(tracker_name.size() < ext.size() || tracker_name.compare(tracker_name.size() - ext.size(), ext.size(), ext) != 0)
            tracker_name += ext;

        g_tracker_file_mutex.lock();
        ifstream file(this -> shared_directory + "/" + tracker_name, ios::binary);
        if(!file.is_open())
        {
            g_tracker_file_mutex.unlock();
            // The specification defines no reply for a failed GET; "<GET fail>"
            // mirrors the other commands' failure replies (documented assumption)
            send_string(this -> get_peer_socket_fd(), encapsulate("GET " + COMMAND_RESULT_FAIL));
            cout << "Peer " + this -> get_peer_str() + " requested tracker file for '" + tracker_name + "', but it could not be found." << endl;
            return;
        }

        // Tracker files are small; read the entire file into memory
        string contents((istreambuf_iterator<char>(file)), istreambuf_iterator<char>());
        file.close();
        g_tracker_file_mutex.unlock();

        // The specification's "FileMD5" is taken to mean the MD5 checksum of the
        // tracker file content sent, so the peer can verify the reply's integrity
        string checksum = md5_of_string(contents).value_or("");

        string reply = encapsulate(COMMAND_RESPONSE_PREFIX + "GET BEGIN")
                     + contents
                     + (contents.empty() || contents.back() != '\n' ? "\n" : "")
                     + encapsulate(COMMAND_RESPONSE_PREFIX + "GET END " + checksum);
        send_string(this -> get_peer_socket_fd(), reply);

        cout << "Peer " + this -> get_peer_str() + " requested tracker file for '" + tracker_name + "' (" + to_string(contents.size()) + " bytes sent)." << endl;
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
        string tf_filename = this -> shared_directory + "/" + args[0] + TrackerFile::FILE_EXTENSION;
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

            // All workers share one mutex so that tracker files are never written concurrently
            g_tracker_file_mutex.lock();

            ofstream tf_str(tf_filename);
            if(tf_obj.try_write_to_stream(tf_str))
            {
                this -> send_result_string(COMMAND_TRACKER_CREATE, COMMAND_RESULT_SUCCESS);
                success = true;
            }
            tf_str.close();

            g_tracker_file_mutex.unlock();

            if(success)
            {
                cout << "Tracker file \"" + args[0] + TrackerFile::FILE_EXTENSION + "\" created for " + args[4] + ":" + args[5] + "." << endl;
                return;
            }
        }
        
        this -> send_result_string(COMMAND_TRACKER_CREATE, COMMAND_RESULT_FAIL);
        return;
    }

    ///
    void TrackerWorker::handle_update_tracker(const vector<string>& ut_args)
    {
        // Specification: <updatetracker filename start_bytes end_bytes ip-address port-number>
        if(ut_args.size() != 5)
        {
            string fail_name = ut_args.empty() ? "?" : ut_args[0];
            this -> send_result_string(COMMAND_TRACKER_UPDATE + " " + fail_name, COMMAND_RESULT_FAIL);
            _debug_print("Malformed updatetracker command.");
            return;
        }

        const string& filename = ut_args[0];

        // Rearrange the arguments into the order try_parse_peer_from_ut_args expects (ip, port, start, end).
        // The parsed PeerInfo receives the current system timestamp, as the specification requires.
        PeerInfo peer;
        vector<string> reordered{ut_args[3], ut_args[4], ut_args[1], ut_args[2]};
        if(!try_parse_peer_from_ut_args(reordered, &peer))
        {
            this -> send_result_string(COMMAND_TRACKER_UPDATE + " " + filename, COMMAND_RESULT_FAIL);
            _debug_print("Malformed updatetracker arguments.");
            return;
        }

        g_tracker_file_mutex.lock();

        // The tracker file must already exist
        string tf_filename = this -> shared_directory + "/" + filename + TrackerFile::FILE_EXTENSION;
        ifstream tf_in(tf_filename);
        TrackerFile tf_obj;
        if(!tf_in.is_open() || !TrackerFile::try_parse_from_stream(tf_in, &tf_obj))
        {
            if(tf_in.is_open())
                tf_in.close();
            g_tracker_file_mutex.unlock();
            this -> send_result_string(COMMAND_TRACKER_UPDATE + " " + filename, COMMAND_RESULT_FILE_ERROR);
            cout << "updatetracker for \"" + filename + "\" rejected: no such tracker file." << endl;
            return;
        }
        tf_in.close();

        // Remove the entries of dead peers (no update received within the timeout), per the specification
        time_t now = time(nullptr);
        for(const PeerInfo& listed_peer : tf_obj.get_peers())
        {
            if((now - listed_peer.time_stamp) > this -> dead_peer_timeout)
            {
                tf_obj.try_remove_peer(listed_peer.addr, listed_peer.port);
                cout << "Peer " + listed_peer.addr + ":" + to_string(listed_peer.port) + " removed from \"" + filename + "\" (timed out)." << endl;
            }
        }

        // Update the entry if this peer is already listed (refreshing its timestamp);
        // otherwise, create a new entry for it
        if(!tf_obj.try_update_peer(peer))
            tf_obj.try_add_peer(peer);

        ofstream tf_out(tf_filename, ios::trunc);
        bool written = tf_out.is_open() && tf_obj.try_write_to_stream(tf_out);
        if(tf_out.is_open())
            tf_out.close();

        g_tracker_file_mutex.unlock();

        if(!written)
        {
            this -> send_result_string(COMMAND_TRACKER_UPDATE + " " + filename, COMMAND_RESULT_FAIL);
            cout << "Failed to write tracker file \"" + filename + TrackerFile::FILE_EXTENSION + "\"." << endl;
            return;
        }

        this -> send_result_string(COMMAND_TRACKER_UPDATE + " " + filename, COMMAND_RESULT_SUCCESS);
        // Routine refreshes are only traced in debug builds; a downloading peer announces every
        // segment it completes, which would otherwise flood the tracker's screen
        _debug_print("Tracker file \"" + filename + TrackerFile::FILE_EXTENSION + "\" updated by " + peer.addr + ":" + to_string(peer.port)
             + " (bytes " + to_string(peer.start_byte) + "-" + to_string(peer.end_byte) + ").");
    }
}