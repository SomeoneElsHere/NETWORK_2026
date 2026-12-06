#include "file_request.hpp"
#include "util/networking/file_segmentation.hpp"
#include "util/networking/peer_worker.hpp"

#include <string>

using namespace std;

namespace peer_to_peer
{
    ///
    FileSegmentWorker::FileSegmentWorker(const int peer_fd, const sockaddr_in& peer_ipv4, const string& shared_directory, const file_segment_info& segment_info) :
        PeerWorker(peer_fd, peer_ipv4, PeerWorker::DEFAULT_WORK_RATE, true),
        shared_directory(shared_directory),
        segment_info(segment_info)
    {}
}