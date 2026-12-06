#pragma once

#include "peer/peer.hpp"
#include "util/networking/file_segmentation.hpp"
#include "util/networking/peer_manager.hpp"
#include "util/networking/peer_worker.hpp"
#include "util/protocol/commands.hpp"
#include "util/protocol/tracker_files.hpp"

#include <fstream>
#include <sstream>

using namespace std;

namespace peer_to_peer
{
    /// The maximum number of concurrent peer requests a file-assembler should be expected to handle at once
    static constexpr size_t MAX_CONCURRENT_PEER_REQUESTS = 16;

    /**
     * An object that connects to multiple peers at once in order to acquire segments
     */
    class MTFileAssembler;

    /**
     * A peer manager used by peers to acquire file segments from multiple other peers concurrently
     */
    class MTFAPeerManager : public PeerManager
    {
        public:
            /**
             * A peer worker that is assigned to obtain a given segment of a file from a particular peer
             */
            class FileSegmentWorker;

        private:
            /// The owner of this peer manager
            MTFileAssembler* owner;

        public:
            /**
             * Creates a new peer manager for a file assembler
             * @param owner The file assembler that owns this peer manager
             */
            MTFAPeerManager(MTFileAssembler* owner);

        protected:
            /**
             * Creates a new file segment worker
             */
            PeerWorker* create_new_worker(int peer_fd, sockaddr_in peer_ipv4) override;
    };

    ///    
    class MTFAPeerManager::FileSegmentWorker : public PeerManager::PeerWorker
    {
        private:
            /// The stream used to generate the GET command to retrieve this peer's next chunk
            ostringstream command_writer;

            /// The segment reception state containing the utility objects this worker uses
            file_segment_receivestate segment_state;
            
            /// The current byte of this file segment worker
            size_t current_byte;
            
            /// The stream used to write to the destination file
            ofstream dest_file;

        protected:
            /// Mutex lock used to prevent multiple segment workers from trying to write to the file at the same time
            mutex file_lock;

        public:
            /// The name, segment start and segment end of the file this worker was assigned to acquire
            const file_segment_info& segment_info;
            
            /// The position within the segment this worker is covering
            file_segment_position segment_position;

            /**
             * Creates a new peer worker that will obtain a file segment
             * @param manager The multi-threaded peer assembler's peer manager that owns this worker
             * @param peer_fd The file descriptor of the socket this worker will listen on
             * @param peer_ipv4 The assigned peer's IP address
             * @param segment_info Information about the file segment to be obtained
             */
            FileSegmentWorker(MTFAPeerManager* manager, const int peer_fd, const sockaddr_in& peer_ipv4, const file_segment_info& segment_info);
        
            /**
             * Cleans up the resources used by this file segment worker
             */
            ~FileSegmentWorker() override;

            /**
             * Determines if the destination file stream is usable
             * @return true if this peer manager's file stream was able to be opened for use
             */
            bool is_open();

        protected:
            /**
             * Retrieves the file assembler peer manager of this worker
             * @return The peer manager of this worker, cast as a MTFAPeerManager.
             */
            MTFAPeerManager* get_manager() { return dynamic_cast<MTFAPeerManager*>(this -> manager); }

            ///
            bool init_worker() override;

            ///
            bool handle_no_message() override;

            ///
            bool handle_received_message(const char* message_buffer, size_t message_len) override;

            ///
            void handle_reception_error(int error_code) override;

            ///
            void handle_shutdown() override;

        private:

    };

    ///
    class MTFileAssembler
    {
        public:
            /// The shared directory
            const string& shared_directory;
            
        private:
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