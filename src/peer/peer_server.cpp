#include "peer_server.hpp"

#include "util/networking/file_segmentation.hpp"
#include "util/networking/misc.hpp"
#include "util/protocol/commands.hpp"
#include "util/misc.hpp"
#include "util/strings.hpp"

// C++ Standard Library
#include <iostream>

// Unix Specification
#include <sys/socket.h>
#include <unistd.h>

using namespace std;

using PeerShareWorker = peer_to_peer::PeerShareManager::PeerShareWorker;

namespace peer_to_peer
{
    ///
    PeerShareManager::PeerShareManager(const string& shared_directory) :
        PeerManager(),
        shared_directory(shared_directory)
    {}

    ///
    PeerManager::PeerWorker* PeerShareManager::create_new_worker(int peer_fd, sockaddr_in peer_ipv4)
    {
        return new PeerShareWorker(
            this,
            peer_fd,
            peer_ipv4,
            true
        );
    }

    ///
    PeerShareWorker::PeerShareWorker(PeerShareManager* manager, int peer_fd, const sockaddr_in& peer_ipv4, bool close_fd_on_completion) :
        PeerWorker(
            manager,
            peer_fd,
            peer_ipv4,
            PeerWorker::DEFAULT_WORK_RATE,
            close_fd_on_completion
        ),
        shared_directory(manager -> shared_directory)
    {
        // The work thread is started only now that this worker is fully constructed
        this -> start_work();
    }

    ///
    string PeerShareWorker::get_peer_str()
    {
        if(this -> peer_str.empty())
            this -> peer_str += this -> peer_address + ':' + to_string(this -> peer_port);

        return this -> peer_str;
    }

    ///
    bool PeerShareWorker::handle_received_message(const char* message_buffer, size_t message_len)
    {
        string command_str;
        if(!try_get_command_str(message_buffer, message_len, &command_str))
        {
            send_string(this -> get_peer_socket_fd(), encapsulate("GET " + COMMAND_RESULT_FAIL));
            _debug_print("Peer-to-peer message was not in command format.");
            return true;
        }

        size_t args_ind = 0;
        vector<string> args;
        if(!command_compare(command_str, "GET", &args_ind)
            || !str_to_args(command_str.substr(args_ind), args)
            || args.size() != 3)
        {
            send_string(this -> get_peer_socket_fd(), encapsulate("GET " + COMMAND_RESULT_FAIL));
            _debug_print("Peer-to-peer command was not a well-formed GET.");
            return true;
        }

        this -> handle_get_chunk(args);
        return true; // the connection stays open for the peer's remaining chunk requests
    }

    ///
    void PeerShareWorker::handle_get_chunk(const vector<string>& args)
    {
        // <GET filename start_byte end_byte>
        string start_str = args[1];
        string end_str = args[2];
        if(!valid_uint(start_str) || !valid_uint(end_str))
        {
            send_string(this -> get_peer_socket_fd(), encapsulate("GET " + COMMAND_RESULT_FAIL));
            return;
        }

        size_t start_byte = stoul(start_str);
        size_t end_byte = stoul(end_str);

        // The 1024-byte chunk size upper limit is strictly enforced, as the specification requires
        if(end_byte <= start_byte || end_byte - start_byte > MAX_CHUNK_SIZE)
        {
            send_string(this -> get_peer_socket_fd(), "<GET invalid>\n");
            cout << "Peer " + this -> get_peer_str() + " requested an invalid chunk of \"" + args[0] + "\" (" + start_str + "-" + end_str + ")." << endl;
            return;
        }

        // Open the shared file in binary mode so chunks of any file can be served
        ifstream file(this -> shared_directory + "/" + args[0], ios::binary | ios::ate);
        if(!file.is_open())
        {
            send_string(this -> get_peer_socket_fd(), encapsulate("GET " + COMMAND_RESULT_FAIL));
            cout << "Peer " + this -> get_peer_str() + " requested \"" + args[0] + "\", which this peer does not share." << endl;
            return;
        }

        size_t have_size = (size_t)file.tellg();
        if(start_byte >= have_size)
        {
            // The requested range is beyond what this peer currently holds
            file.close();
            send_string(this -> get_peer_socket_fd(), encapsulate("GET " + COMMAND_RESULT_FAIL));
            return;
        }

        // A peer that is still downloading may legally serve a shorter tail chunk
        size_t chunk_size = min(end_byte, have_size) - start_byte;

        file.seekg(start_byte);
        file_segment_sendstate state;
        state.sockfd = this -> get_peer_socket_fd();
        state.fstr = &file;

        int error_code = 0;
        bool sent = state.try_read_chunk() && state.try_send_chunk(chunk_size, &error_code);

        file.close();

        if(sent)
            cout << "Peer " + this -> get_peer_str() + " requested bytes " + start_str + "-" + to_string(start_byte + chunk_size) + " of \"" + args[0] + "\"." << endl;
        else
            cout << "A chunk of \"" + args[0] + "\" could not be sent to peer " + this -> get_peer_str() + ". Error code: " + to_string(error_code) << endl;
    }
}
