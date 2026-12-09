#pragma once

#include "util/networking/file_segmentation.hpp"
#include "util/protocol/tracker_files.hpp"

// C++ Standard Library
#include <fstream>
#include <functional>
#include <mutex>
#include <ostream>
#include <string>
#include <vector>

using namespace std;

namespace peer_to_peer
{
    /// The maximum number of concurrent peer connections a file assembly should use at once
    static constexpr size_t MAX_CONCURRENT_PEER_REQUESTS = 16;

    /**
     * An object that connects to multiple peers at once in order to acquire
     * mutually exclusive segments of a file, committing each segment to the
     * destination file as soon as all segments before it are present.
     *
     * Download strategy, per the specification:
     *  - The file is divided into segments (SEGMENT_SIZE bytes each)
     *  - Segments are chosen sequentially
     *  - For each segment the listed peer with the newest timestamp is preferred
     *  - Each segment is downloaded in chunks of at most MAX_CHUNK_SIZE (1024) bytes
     *  - The destination file is always prefix-contiguous (bytes 0..mark),
     *    so the peer can serve the parts it already has, and after every
     *    completed segment the tracker server is notified via updatetracker
     *  - A partially downloaded file on disk keeps its bytes; the download
     *    resumes from the first missing byte instead of starting over
     *  - Peers that cannot be reached are skipped; remaining peers are tried
     */
    class MTFileAssembler
    {
        private:
            /// The directory the file (and its temporary part files) is stored in
            const string& shared_directory;

            /// The tracker file information describing the file to assemble and its source peers
            const TrackerFile& file_info;

            /// A stream that download progress events are written to (e.g. cout)
            ostream& log;

            /// A prefix prepended to download progress events (e.g. "Peer5 ")
            string event_prefix;

            /// Artificial delay between downloaded chunks, in milliseconds (0 = no delay)
            int chunk_delay_ms;

            /// Called with the new prefix length every time the contiguous prefix grows (may be nullptr)
            function<void(unsigned long long)> on_prefix_growth;

            /// The destination file, open for appending the contiguous prefix during an assembly
            ofstream dest;

            /// The exclusive end byte of the contiguous prefix already in the destination file
            unsigned long long commit_mark;

            /// The mutex that protects the commit mark, the destination stream, and the log
            mutex commit_mutex;

        public:
            /**
             * Creates a new multithreaded file assembler
             * @param shared_directory The directory the assembled file (and part files) go in
             * @param file_info The tracker file data describing the file and the peers sharing it
             * @param log The stream to write progress events to
             * @param event_prefix A prefix prepended to progress events (e.g. "Peer5 "); may be empty
             * @param chunk_delay_ms Artificial delay between downloaded chunks, in milliseconds
             * @param on_prefix_growth Callback invoked with the new contiguous prefix length whenever it grows; may be nullptr
             */
            MTFileAssembler(const string& shared_directory, const TrackerFile& file_info, ostream& log,
                            const string& event_prefix = "", int chunk_delay_ms = 0,
                            function<void(unsigned long long)> on_prefix_growth = nullptr);

            /** Assembly is not copyable (it manages shared thread state) */
            MTFileAssembler(const MTFileAssembler&) = delete;

            /**
             * Attempts to download the file described by this assembler's tracker
             * file information, in mutually exclusive segments from multiple peers
             * at once, committing segments in order as they arrive.
             * @return true if the file was assembled in its entirety; otherwise, false
             */
            bool try_assemble();

        private:
            /**
             * The thread routine of a segment worker: connects to one peer and
             * downloads its list of assigned segments chunk-by-chunk
             * @param peer The peer to connect to
             * @param segments The segments assigned to the peer (mutually exclusive with other workers)
             * @param failed_segments Shared list the segments that could not be downloaded are appended to (protected by failed_mutex)
             * @param failed_mutex The mutex that protects the shared failed segment list
             */
            void download_segments_from_peer(PeerInfo peer, vector<file_segment_info> segments,
                                             vector<file_segment_info>& failed_segments, mutex& failed_mutex);

            /**
             * Attempts to download one segment chunk-by-chunk from an open peer connection
             * @param sockfd The socket file descriptor of the peer connection
             * @param segment The segment to download
             * @param peer_str The identifier string (address:port) of the connected peer, for display purposes
             * @return true if the segment was downloaded and committed; otherwise, false
             */
            bool try_download_segment(int sockfd, const file_segment_info& segment, const string& peer_str);

            /**
             * Appends every complete part file that continues the contiguous
             * prefix, in order, and reports prefix growth. Must be called with
             * no assumption about which segments exist; thread-safe.
             */
            void commit_completed_segments();

            /**
             * The path of the temporary part file a segment is stored in until committing
             * @param segment The segment to get the part file path of
             * @return The part file path of the specified segment
             */
            string get_part_path(const file_segment_info& segment) const;
    };
}
