#pragma once

#include "peer/peer.hpp"
#include "util/networking/file_segmentation.hpp"
#include "util/networking/peer_manager.hpp"
#include "util/networking/peer_worker.hpp"
#include "util/protocol/commands.hpp"
#include "util/protocol/tracker_files.hpp"

using namespace std;

namespace peer_to_peer
{
    /**
     * A peer manager used by peers to acquire file segments from multiple other peers concurrently
     */
    class MTFAPeerManager : public PeerManager
    {
        
    };

    /**
     * A peer worker that is assigned to obtain a given segment of a file from a particular peer
     */
    class FileSegmentWorker : public PeerWorker
    {
        public:
            /// The shared directory
            const string& shared_directory;

            /// The name, segment start and segment end of the file this worker was assigned to acquire
            const file_segment_info& segment_info;

            /**
             * Creates a new peer worker that will obtain a file segment
             * @param peer_fd The file descriptor of the socket this worker will listen on
             * @param peer_ipv4 The assigned peer's IP address
             * @param shared_directory The shared directory the file will be written in
             * @param segment_info Information about the file segment to be obtained
             */
            FileSegmentWorker(const int peer_fd, const sockaddr_in& peer_ipv4, const string& shared_directory, const file_segment_info& segment_info);
    };

    /**
     * An object that connects to multiple peers at once in order to acquire segments
     */
    class MTFileAssembler
    {
        private:
            /// The shared directory
            const string& shared_directory;

            /// The tracker file that determines where this object should obtain each segment
            TrackerFile& file_info;
            
            /// The peer manager responsible for managing connections to different peers for the purposes of requesting file data
            MTFAPeerManager peer_manager;

        public:
            /**
             * Creates a new multithreaded file assembler
             */
            MTFileAssembler(const string& shared_directory, TrackerFile& file_info);
    };
}