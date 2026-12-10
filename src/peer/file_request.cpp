#include "file_request.hpp"

#include "util/networking/misc.hpp"
#include "util/protocol/commands.hpp"
#include "util/misc.hpp"
#include "util/strings.hpp"

// C++ Standard Library
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <thread>
#include <vector>

// Unix Specification
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

using namespace std;

namespace peer_to_peer
{
    /// The number of seconds a connection attempt to a peer may take before it is given up
    static constexpr int PEER_CONNECT_TIMEOUT_SECONDS = 3;

    /// The number of seconds a chunk request may stall before the peer connection is given up
    static constexpr int PEER_TRANSFER_TIMEOUT_SECONDS = 10;

    /// The number of times a chunk request is attempted before its segment is considered failed
    static constexpr int MAX_CHUNK_ATTEMPTS = 3;

    /**
     * Determines whether bytes peeked from a peer connection are an error reply
     * instead of chunk data. Error replies are matched exactly (the protocol defines
     * only "<GET fail>" and "<GET invalid>"), so file chunks that happen to
     * start with '<' are not mistaken for errors.
     * @param peeked The bytes peeked from the socket
     * @param length The number of bytes peeked
     * @return true if the peeked bytes are an error reply; otherwise, false
     */
    bool is_get_error_reply(const char peeked[], size_t length)
    {
        static const char ERR_FAIL[] = "<GET fail>\n";
        static const char ERR_INVALID[] = "<GET invalid>\n";
        static const size_t ERR_FAIL_LEN = sizeof(ERR_FAIL) - 1;
        static const size_t ERR_INVALID_LEN = sizeof(ERR_INVALID) - 1;

        if(length >= ERR_FAIL_LEN && memcmp(peeked, ERR_FAIL, ERR_FAIL_LEN) == 0)
            return true;
        if(length >= ERR_INVALID_LEN && memcmp(peeked, ERR_INVALID, ERR_INVALID_LEN) == 0)
            return true;
        return false;
    }

    /**
     * Opens a TCP connection to a peer with a connect timeout, so stale tracker
     * entries (peers that have since terminated) fail fast instead of hanging
     * on the TCP retransmission timer
     * @param peer_addr The address of the peer to connect to
     * @param error_code The memory location to store the error code, if the connection attempt fails
     * @return The socket file descriptor of the established connection, or -1 on failure
     */
    int try_connect_with_timeout(const sockaddr_in& peer_addr, int* error_code)
    {
        int sockfd = socket(AF_INET, SOCK_STREAM, 0);
        if(sockfd < 0)
        {
            fails_with_errno(true, error_code);
            return -1;
        }

        // Connect with a timeout: attempt in non-blocking mode, await writability
        int flags = fcntl(sockfd, F_GETFL, 0);
        fcntl(sockfd, F_SETFL, flags | O_NONBLOCK);
        int rc = connect(sockfd, (const sockaddr*)&peer_addr, sizeof(peer_addr));
        if(rc < 0 && errno != EINPROGRESS)
        {
            fails_with_errno(true, error_code);
            close(sockfd);
            return -1;
        }
        if(rc < 0)
        {
            fd_set wfds;
            FD_ZERO(&wfds);
            FD_SET(sockfd, &wfds);
            timeval tv{PEER_CONNECT_TIMEOUT_SECONDS, 0};
            rc = select(sockfd + 1, nullptr, &wfds, nullptr, &tv);
            if(rc <= 0)
            {
                if(error_code != nullptr)
                    *error_code = (rc == 0) ? ETIMEDOUT : errno;
                close(sockfd);
                return -1;
            }

            // The socket is writable; the connection attempt decided one way or the other
            int connect_error = 0;
            socklen_t len = sizeof(connect_error);
            getsockopt(sockfd, SOL_SOCKET, SO_ERROR, &connect_error, &len);
            if(connect_error != 0)
            {
                if(error_code != nullptr)
                    *error_code = connect_error;
                close(sockfd);
                return -1;
            }
        }
        fcntl(sockfd, F_SETFL, flags); // restore blocking mode for the transfer phase

        // A chunk transfer may never stall indefinitely either
        timeval timeout{PEER_TRANSFER_TIMEOUT_SECONDS, 0};
        setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
        setsockopt(sockfd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

        return sockfd;
    }

    ///
    MTFileAssembler::MTFileAssembler(const string& shared_directory, const TrackerFile& file_info, ostream& log,
                                     const string& event_prefix, int chunk_delay_ms,
                                     function<void(unsigned long long)> on_prefix_growth) :
        shared_directory(shared_directory),
        file_info(file_info),
        log(log),
        event_prefix(event_prefix),
        chunk_delay_ms(chunk_delay_ms),
        on_prefix_growth(on_prefix_growth),
        commit_mark(0)
    {}

    ///
    string MTFileAssembler::get_part_path(const file_segment_info& segment) const
    {
        return this -> shared_directory + "/" + segment.filename + ".part_" + to_string(segment.start_byte);
    }

    ///
    void MTFileAssembler::commit_completed_segments()
    {
        const unsigned long long mark_before = this -> commit_mark;
        {
            lock_guard<mutex> guard(this -> commit_mutex);

            const size_t filesize = this -> file_info.get_filesize();
            while(this -> commit_mark < filesize)
            {
                size_t seg_end = min(this -> commit_mark + (unsigned long long)SEGMENT_SIZE, (unsigned long long)filesize);
                string part_path = this -> shared_directory + "/" + this -> file_info.get_filename()
                                 + ".part_" + to_string(this -> commit_mark);

                // Only a complete part file may be committed
                std::error_code ec;
                if(!filesystem::exists(part_path, ec) || filesystem::file_size(part_path, ec) != seg_end - commit_mark)
                    break;

                if(!this -> dest.is_open())
                {
                    this -> dest.open(this -> shared_directory + "/" + this -> file_info.get_filename(),
                                      ios::binary | ios::app);
                    if(!this -> dest.is_open())
                        break;
                }

                ifstream part(part_path, ios::binary);
                this -> dest << part.rdbuf();
                this -> dest.flush();
                part.close();
                filesystem::remove(part_path);

                this -> commit_mark = seg_end;
            }
        }

        // Only after a complete segment is committed does the peer update its
        // record and tell the tracker server it has this part of the file. The
        // announcement is made outside the lock, so a slow tracker server can
        // never hold up the download threads.
        if(this -> commit_mark > mark_before && this -> on_prefix_growth != nullptr)
            this -> on_prefix_growth(this -> commit_mark);
    }

    ///
    bool MTFileAssembler::try_assemble()
    {
        const string filename = this -> file_info.get_filename();
        size_t filesize = this -> file_info.get_filesize();
        string dest_path = this -> shared_directory + "/" + filename;

        if(filesize == 0)
        {
            log << this -> event_prefix + "Tracker file for \"" + filename + "\" reports a filesize of 0." << endl;
            return false;
        }

        // Resume support: the destination file is always prefix-contiguous, so its
        // existing bytes are kept and the download resumes from the first missing byte
        {
            std::error_code ec;
            if(filesystem::exists(dest_path, ec))
                this -> commit_mark = (unsigned long long)filesystem::file_size(dest_path, ec);
        }
        if(this -> commit_mark >= filesize)
            return true; // already fully downloaded
        if(this -> commit_mark > 0)
            log << this -> event_prefix + "Resuming \"" + filename + "\" from byte " + to_string(this -> commit_mark) << endl;

        // -- Step 1: divide the missing bytes into segments, chosen sequentially --
        vector<file_segment_info> segments;
        for(size_t start = this -> commit_mark; start < filesize; start += SEGMENT_SIZE)
            segments.push_back(file_segment_info{filename, start, min(start + SEGMENT_SIZE, filesize)});

        // Segments whose part files survived an interrupted download do not need downloading
        {
            std::error_code ec;
            vector<file_segment_info> remaining;
            for(const file_segment_info& segment : segments)
            {
                if(filesystem::exists(this -> get_part_path(segment), ec)
                    && filesystem::file_size(this -> get_part_path(segment), ec) == segment.total_bytes())
                    continue; // already downloaded by a previous attempt; committed below
                remaining.push_back(segment);
            }
            segments.swap(remaining);
        }

        // -- Step 2: commit whatever survived previous attempts, growing the prefix immediately --
        this -> commit_completed_segments();
        if(this -> commit_mark >= filesize)
            return true; // previous attempt had downloaded everything; nothing left to do

        // -- Step 3: sort the listed peers by timestamp (newest first, per the specification) --
        vector<PeerInfo> peers = this -> file_info.get_peers();
        sort(peers.begin(), peers.end(),
             [](const PeerInfo& a, const PeerInfo& b) { return a.time_stamp > b.time_stamp; });

        if(peers.empty())
        {
            log << this -> event_prefix + "Tracker file for \"" + filename + "\" lists no peers." << endl;
            return false;
        }

        // -- Step 4: assign each segment to a peer that covers it (mutually exclusive).
        //            Peers are considered newest-first, preferring the one with the
        //            fewest segments so far, so neighboring segments spread over
        //            different peers and download in parallel --
        map<peer_identity_t, size_t> assigned_peer_index; // peer -> index into download_groups
        vector<pair<PeerInfo, vector<file_segment_info>>> download_groups;
        for(const file_segment_info& segment : segments)
        {
            const PeerInfo* chosen = nullptr;
            size_t fewest_assigned = SIZE_MAX;
            for(const PeerInfo& peer : peers)
            {
                if(peer.start_byte <= segment.start_byte && peer.end_byte >= segment.end_byte)
                {
                    size_t assigned_count = 0;
                    auto group_it = assigned_peer_index.find(peer.get_identity());
                    if(group_it != assigned_peer_index.end())
                        assigned_count = download_groups[group_it -> second].second.size();

                    if(assigned_count < fewest_assigned)
                    {
                        chosen = &peer;
                        fewest_assigned = assigned_count;
                    }
                }
            }

            if(chosen == nullptr)
            {
                // No listed peer covers this segment; it is retried later against every peer
                chosen = &peers[0];
            }

            peer_identity_t identity = chosen -> get_identity();
            if(assigned_peer_index.find(identity) == assigned_peer_index.end())
            {
                assigned_peer_index[identity] = download_groups.size();
                download_groups.push_back({*chosen, {}});
            }
            download_groups[assigned_peer_index[identity]].second.push_back(segment);
        }

        // -- Step 5: download the segment groups concurrently, one thread per peer --
        vector<file_segment_info> failed_segments;
        mutex failed_mutex;
        {
            size_t worker_count = min(download_groups.size(), MAX_CONCURRENT_PEER_REQUESTS);
            vector<thread> workers;
            for(size_t i = 0; i < worker_count; i ++)
            {
                workers.push_back(thread(&MTFileAssembler::download_segments_from_peer, this,
                                         download_groups[i].first, download_groups[i].second,
                                         ref(failed_segments), ref(failed_mutex)));
            }

            // Any group above the concurrency cap is appended to the failed list and retried below
            for(size_t i = worker_count; i < download_groups.size(); i ++)
            {
                failed_segments.insert(failed_segments.end(),
                                       download_groups[i].second.begin(), download_groups[i].second.end());
            }

            for(thread& worker : workers)
                worker.join();
        }

        // -- Step 6: retry failed segments against every covering peer (newest first).
        //            One connection to a serving peer is kept while it works, instead of a new
        //            connection per segment, which would overload the serving peers' listen queues --
        size_t retries_without_progress = 0;
        while(!failed_segments.empty() && retries_without_progress < 2)
        {
            vector<file_segment_info> retry_segments;
            failed_mutex.lock();
            retry_segments.swap(failed_segments);
            failed_mutex.unlock();

            const PeerInfo* connected_peer = nullptr;
            int sockfd = -1;
            string peer_str;
            auto drop_connection = [&connected_peer, &sockfd]()
            {
                if(sockfd >= 0)
                    close(sockfd);
                sockfd = -1;
                connected_peer = nullptr;
            };

            size_t recovered = 0;
            for(const file_segment_info& segment : retry_segments)
            {
                bool downloaded = false;
                for(const PeerInfo& peer : peers)
                {
                    if(peer.start_byte > segment.start_byte || peer.end_byte < segment.end_byte)
                        continue; // this peer does not have this segment

                    if(connected_peer == nullptr || connected_peer -> get_identity() != peer.get_identity())
                    {
                        drop_connection();
                        sockaddr_in peer_addr;
                        if(!try_create_socket_address((uint16_t)peer.port, peer.addr, &peer_addr, nullptr))
                            continue;
                        sockfd = try_connect_with_timeout(peer_addr, nullptr);
                        if(sockfd < 0)
                        {
                            sockfd = -1;
                            continue;
                        }
                        connected_peer = &peer;
                        peer_str = peer.addr + ":" + to_string(peer.port);
                    }

                    downloaded = this -> try_download_segment(sockfd, segment, peer_str);
                    if(downloaded)
                        break;
                    drop_connection(); // this connection can no longer be trusted; try the next covering peer
                }

                if(downloaded)
                    recovered ++;
                else
                {
                    failed_mutex.lock();
                    failed_segments.push_back(segment);
                    failed_mutex.unlock();
                }
            }
            drop_connection();

            retries_without_progress = (recovered == 0) ? retries_without_progress + 1 : 0;
        }

        // -- Step 7: commit whatever the retry pass recovered --
        this -> commit_completed_segments();

        if(this -> commit_mark < filesize)
        {
            // The current prefix, any downloaded part files, and the cached tracker
            // file are kept so the download resumes where it stopped next time
            if(this -> dest.is_open())
                this -> dest.close();
            log << this -> event_prefix + "Download of \"" + filename + "\" incomplete ("
                + to_string(this -> commit_mark) + "/" + to_string(filesize) + " bytes)." << endl;
            return false;
        }

        if(this -> dest.is_open())
            this -> dest.close();

        std::error_code ec;
        return filesystem::file_size(dest_path, ec) == filesize;
    }

    ///
    void MTFileAssembler::download_segments_from_peer(PeerInfo peer, vector<file_segment_info> segments,
                                                      vector<file_segment_info>& failed_segments, mutex& failed_mutex)
    {
        string peer_str = peer.addr + ":" + to_string(peer.port);

        sockaddr_in peer_addr;
        if(!try_create_socket_address((uint16_t)peer.port, peer.addr, &peer_addr, nullptr))
        {
            log << this -> event_prefix + "Peer entry " + peer_str + " has an invalid address; skipping." << endl;
            failed_mutex.lock();
            failed_segments.insert(failed_segments.end(), segments.begin(), segments.end());
            failed_mutex.unlock();
            return;
        }

        int error_code = 0;
        int sockfd = try_connect_with_timeout(peer_addr, &error_code);
        if(sockfd < 0)
        {
            // The tracker data may be stale; a failed attempt moves the segments to the retry pass
            log << this -> event_prefix + "Could not reach peer " + peer_str + "; its " + to_string(segments.size()) + " segment(s) will be retried." << endl;
            failed_mutex.lock();
            failed_segments.insert(failed_segments.end(), segments.begin(), segments.end());
            failed_mutex.unlock();
            return;
        }

        for(size_t i = 0; i < segments.size(); i ++)
        {
            if(!this -> try_download_segment(sockfd, segments[i], peer_str))
            {
                // This connection can no longer be trusted; the failed segment and
                // every segment after it move to the retry pass (over a fresh connection)
                failed_mutex.lock();
                failed_segments.insert(failed_segments.end(), segments.begin() + i, segments.end());
                failed_mutex.unlock();
                close(sockfd);
                return;
            }
        }

        close(sockfd);
    }

    ///
    bool MTFileAssembler::try_download_segment(int sockfd, const file_segment_info& segment, const string& peer_str)
    {
        ofstream part_file(this -> get_part_path(segment), ios::binary | ios::trunc);
        if(!part_file.is_open())
            return false;

        static const string ERR_FAIL = "<GET fail>\n";
        static const string ERR_INVALID = "<GET invalid>\n";

        size_t current_byte = segment.start_byte;
        file_segment_position position(segment, current_byte);

        while(true)
        {
            // Chunk requests strictly respect the specification's 1024-byte maximum chunk size
            size_t chunk_end = position.get_chunk_end();
            size_t expected = chunk_end - current_byte;
            string request = "<GET " + segment.filename + " " + to_string(current_byte) + " " + to_string(chunk_end) + ">\n";

            vector<char> chunk(expected);
            size_t received = 0;
            bool chunk_ok = false;
            bool reply_seen = false; // re-issuing the request is only safe while no reply byte has been seen

            for(int attempt = 1; attempt <= MAX_CHUNK_ATTEMPTS && !chunk_ok; attempt ++)
            {
                if(reply_seen)
                    break;

                if(send_string(sockfd, request) <= 0)
                    break; // connection is dead; asking again would fail the same way

                // Peek until enough bytes have arrived to tell an error reply apart
                // from chunk data. The peek BLOCKS (the socket's receive timeout is
                // the stall guard), so chunk data is detected as soon as it arrives.
                // Error replies are matched exactly, so file chunks that happen to
                // start with '<' are not mistaken for errors.
                bool decided = false, is_error = false, connection_lost = false;
                while(!decided)
                {
                    char peekbuf[16];
                    ssize_t n = recv(sockfd, peekbuf, min(expected, sizeof(peekbuf)), MSG_PEEK);
                    if(n > 0)
                    {
                        string got(peekbuf, peekbuf + n);
                        bool could_still_be_error =
                            (got.size() < ERR_FAIL.size() && ERR_FAIL.compare(0, got.size(), got) == 0)
                            || (got.size() < ERR_INVALID.size() && ERR_INVALID.compare(0, got.size(), got) == 0);

                        if(got.rfind(ERR_FAIL, 0) == 0 || got.rfind(ERR_INVALID, 0) == 0)
                        {
                            is_error = true;  // definitely an error reply
                            decided = true;
                        }
                        else if(!could_still_be_error || (size_t)n == expected)
                        {
                            decided = true;   // definitely chunk data
                        }
                        // Otherwise the bytes match the beginning of an error reply;
                        // the next peek blocks until the disambiguating bytes arrive
                    }
                    else
                    {
                        connection_lost = true; // closed, timed out, or a genuine socket error
                        decided = true;
                    }
                }

                if(connection_lost)
                    continue; // no usable reply; ask again while attempts remain

                if(is_error)
                {
                    // The peer refuses this range (usually: it does not have it); retrying is pointless
                    char errbuf[64] = {'\0'};
                    recv(sockfd, errbuf, sizeof(errbuf) - 1, 0);
                    _debug_print("Chunk request refused: " + string(errbuf));
                    part_file.close();
                    return false;
                }

                // Read exactly the expected number of chunk bytes (TCP may deliver the chunk in pieces).
                // A stall after the first byte desynchronizes the request/response pairing,
                // so no further attempt is made on this connection.
                reply_seen = true;
                while(received < expected)
                {
                    ssize_t n = recv(sockfd, chunk.data() + received, expected - received, 0);
                    if(n <= 0)
                        break;
                    received += (size_t)n;
                }
                chunk_ok = (received == expected);
            }

            if(!chunk_ok)
            {
                part_file.close();
                return false;
            }

            part_file.write(chunk.data(), received);
            part_file.flush();

            {
                // Display of necessary events, per the specification
                lock_guard<mutex> log_guard(this -> commit_mutex);
                log << this -> event_prefix + "downloading " + to_string(current_byte) + " to " + to_string(chunk_end)
                    + " bytes of " + segment.filename + " from " + peer_str << endl;
            }

            // An optional artificial delay between chunks (used to pace demonstrations)
            if(this -> chunk_delay_ms > 0)
                this_thread::sleep_for(chrono::milliseconds(this -> chunk_delay_ms));

            if(!position.try_move_one_chunk())
                break; // the end of the segment has been reached
        }

        part_file.close();

        // The segment is complete: commit it (if all segments before it are present),
        // so the peer can serve the new prefix and the tracker server learns about it
        this -> commit_completed_segments();
        return true;
    }
}
