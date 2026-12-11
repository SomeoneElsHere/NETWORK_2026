#pragma once

#include "util/core.hpp"
#include "util/networking/file_segmentation.hpp"
#include "util/networking/peer_manager.hpp"
#include "util/networking/peer_worker.hpp"
#include "util/protocol/commands.hpp"
#include "util/protocol/tracker_files.hpp"

#include <mutex>
#include <sstream>
#include <thread>

using namespace std;

namespace peer_to_peer
{
    /// The maximum number of concurrent peer requests a file-assembler should be expected to handle at once
    static constexpr size_t MAX_CONCURRENT_PEER_REQUESTS = 16;

    /**
     * An object that connects to multiple peers at once in order to acquire segments,
     * which it combines together until the complete file is obtained
     */
    class MTFileDownloader;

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
            MTFileDownloader* owner;

        public:
            /**
             * Creates a new peer manager for a file assembler
             * @param owner The file assembler that owns this peer manager
             */
            MTFAPeerManager(MTFileDownloader* owner);

            /**
             * Attempts to open a peer connection and create a worker for a given file segment
             * @param peer_ipv4 The IP address and port of the peer to attempt connection to
             * @param segment_info A reference to the file segment information
             * @return The result indicating the success/failure of opening the peer connection
             */
            op_result try_open_segment_peer_connection(sockaddr_in peer_ipv4, const file_segment_info& segment_info);

        protected:
            /**
             * Creates a new file segment worker
             * @param data The data segment used by the worker
             */
            PeerWorker* create_new_worker(int peer_fd, sockaddr_in peer_ipv4, optional<void*> data) override;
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

            /// The number of bytes written/read during the last chunk operation
            ssize_t last_bytes;

            /// A structure representing a GET command to be issued by this segment worker to retrieve a chunk
            command_instance get_command;

        protected:
            /// Mutex lock used to prevent multiple segment workers from trying to write to the file at the same time
            mutex file_lock;

        public:
            /// The name, segment start and segment end of the file this worker was assigned to acquire
            file_segment_info segment_info;
            
            /// The position within the segment this worker is covering
            file_segment_position segment_position;

            /// The filename used to store this segment
            const string segment_filename;

            /**
             * Creates a new peer worker that will obtain a file segment
             * @param manager The multi-threaded peer assembler's peer manager that owns this worker
             * @param peer_fd The file descriptor of the socket this worker will listen on
             * @param peer_ipv4 The assigned peer's IP address
             * @param segment_info Information about the file segment to be obtained
             */
            FileSegmentWorker(MTFAPeerManager* manager, const int peer_fd, const sockaddr_in& peer_ipv4, file_segment_info segment_info);
        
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
            bool work_iterate() override;

            ///
            void handle_shutdown() override;

        private:
            /**
             * Attempts to open a file for writing to correspond with a given file segment
             * @param start_byte The start byte of the segment
             * @param end_byte The end byte of the segment
             */
            bool try_set_fstream(size_t start_byte, size_t end_byte);

            /**
             * Attempts to send a GET request to the peer for the next chunk
             * @return The result indicating the success/failure of sending the GET command
             */
            op_result try_request_next_chunk();
    };

    ///
    class MTFileDownloader
    {
        private:
            /// The tracker file that determines where this object should obtain each segment
            TrackerFile file_info;

            /// Whether the assembly thread has completed
            bool assembly_complete;
            
        public:
            /// The shared directory
            const string& shared_directory;

            /// The peer manager responsible for managing connections to different peers for the purposes of requesting file data
            MTFAPeerManager* peer_manager;

            /**
             * Creates a new multithreaded file assembler
             */
            MTFileDownloader(TrackerFile file_info, const string& shared_directory);

            /**
             * Cleans up the resources used by this file assembler
             */
            ~MTFileDownloader();

            /**
             * Attempts to assemble the file detailed in the tracker file,
             * seeking out the peers holding the parts needed for the file to be able to be assembled
             */
            bool start_download();

            /**
             * Checks whether the full file is completely downloaded and assembled
             * @return true if the file is fully complete and this assembler is no longer needed; otherwise, false
             */
            bool is_file_finished();

            /**
             * Checks whether this file downloader is currently downloading and/or assembling the file
             * @return true if this file downloader is still performing work; otherwise, false
             */
            bool is_working();

            /**
             * Assembles the file by searching the shared directory for file segments and combining them
             * until no more combinations can be made or the file is completed
             */
            void assemble_file();
        
        private:
            /**
             * Generates a segment filename for the file being downloaded using a given byte range
             * @param start_byte The position in the file the segment's coverage starts
             * @param end_byte The position in the file the segment's coverage ends
             * @return A filename that can be used to store the segment
             */
            string get_temp_segment_filename(size_t start_byte, size_t end_byte);
    };
}