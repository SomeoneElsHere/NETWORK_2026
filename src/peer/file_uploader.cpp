#include "peer/file_uploader.hpp"
#include "util/misc.hpp"
#include "util/networking/file_segmentation.hpp"
#include "util/networking/misc.hpp"
#include "util/networking/peer_manager.hpp"
#include "util/networking/peer_worker.hpp"
#include "util/protocol/commands.hpp"

// C++ Standard Library
#include <chrono>
#include <string>
#include <vector>

// Unix Specification
#include <arpa/inet.h>
#include <unistd.h>

using namespace std;
using namespace std::chrono;

using FileUploadWorker = peer_to_peer::MTUploadPeerManager::FileUploadWorker;

namespace peer_to_peer
{
    ///
    MTUploadPeerManager::MTUploadPeerManager(const string& shared_directory) :
        PeerManager(),
        shared_directory(shared_directory)
    {}

    ///
    PeerManager::PeerWorker* MTUploadPeerManager::create_new_worker(int peer_fd, sockaddr_in peer_ipv4, optional<void*> _)
    {
        return new MTUploadPeerManager::FileUploadWorker(
            this,
            peer_fd,
            peer_ipv4,
            true
        );
    }

    ///
    FileUploadWorker::FileUploadWorker(MTUploadPeerManager* manager, int peer_fd, const sockaddr_in& peer_ipv4, bool close_fd_on_completion) :
        PeerWorker(
            manager,
            peer_fd,
            peer_ipv4,
            PeerWorker::DEFAULT_WORK_RATE,
            close_fd_on_completion,
            PeerWorker::DEFAULT_MESSAGE_BUFFER_SIZE
        ) {}

    ///
    FileUploadWorker::~FileUploadWorker() {}

    ///
    string FileUploadWorker::get_shared_filename(string filename) {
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
    bool FileUploadWorker::handle_received_message(const char* message_buffer, size_t message_len)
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
                if(command_inst.name == "GET" && command_inst.arguments.size() == 3)
                {
                    file_segment_info f_info{
                        command_inst.arguments[0],
                        stoul(command_inst.arguments[1]),
                        stoul(command_inst.arguments[2])
                    };

                    if(f_info.total_bytes() > MAX_CHUNK_SIZE)
                    {
                        send_string(this -> get_peer_socket_fd(), encapsulate(COMMAND_GET + " invalid"));
                        return false;
                    }
                
                    ifstream fstr(this -> get_shared_filename(f_info.filename));
                    if(!fstr.is_open())
                    {
                        send_string(this -> get_peer_socket_fd(), encapsulate(COMMAND_GET + " invalid"));
                        return false;
                    }

                    ssize_t written_bytes;
                    file_segment_sendstate f_state;
                    f_state.fstr = &fstr;
                    f_state.sockfd = this -> get_peer_socket_fd();
                    f_state.out_byte_count = &written_bytes;
                    
                    fstr.ignore(f_info.start_byte);
                
                    f_state.clear_buffer();
                    if(!f_state.try_read_chunk() || !f_state.try_send_chunk(written_bytes))
                    {
                        _debug_print("Couldn't read or send chunk!");
                        return false;
                    }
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
}