#include "file_request.hpp"
#include "util/networking/file_segmentation.hpp"
#include "util/networking/peer_manager.hpp"
#include "util/networking/peer_worker.hpp"

#include <string>

using namespace std;

using FileSegmentWorker = peer_to_peer::MTFAPeerManager::FileSegmentWorker;

namespace peer_to_peer
{
    ///
    MTFAPeerManager::MTFAPeerManager(MTFileAssembler* owner) :
        PeerManager(MAX_CONCURRENT_PEER_REQUESTS, PeerManager::DEFAULT_PEER_MANAGE_DELAY),
        owner(owner)
    {}

    ///
    FileSegmentWorker::FileSegmentWorker(MTFAPeerManager* manager, const int peer_fd, const sockaddr_in& peer_ipv4, const file_segment_info& segment_info) :
        PeerWorker(manager, peer_fd, peer_ipv4, PeerWorker::DEFAULT_WORK_RATE, true),
        segment_state(peer_fd, this -> dest_file),
        current_byte(0),
        dest_file(segment_info.get_shared_path(manager -> owner -> shared_directory)),
        file_lock(),
        segment_info(segment_info),
        segment_position(segment_info, this -> current_byte)
    {}

    ///
    bool FileSegmentWorker::init_worker()
    { 
        if(!this -> is_open())
            return false;
        this -> dest_file.seekp(this -> segment_info.start_byte);

        // Send the first chunk request

        return true;
    }

    ///
    bool FileSegmentWorker::handle_no_message()
    {
        return false;
    }

    ///
    bool FileSegmentWorker::handle_received_message(const char* message_buffer, size_t message_len)
    {
        return true;
    }

    ///
    void FileSegmentWorker::handle_reception_error(int error_code)
    {

    }

    ///
    void FileSegmentWorker::handle_shutdown()
    {

    }
}