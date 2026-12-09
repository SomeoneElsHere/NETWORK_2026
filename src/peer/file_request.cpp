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
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

using namespace std;

namespace peer_to_peer
{
    ///
    MTFileAssembler::MTFileAssembler(const string& shared_directory, const TrackerFile& file_info, ostream& log) :
        shared_directory(shared_directory),
        file_info(file_info),
        log(log)
    {}

    ///
    string MTFileAssembler::get_part_path(const file_segment_info& segment) const
    {
        return this -> shared_directory + "/" + segment.filename + ".part_" + to_string(segment.start_byte);
    }

    ///
    bool MTFileAssembler::try_assemble()
    {
        const string filename = this -> file_info.get_filename();
        size_t filesize = this -> file_info.get_filesize();
        string dest_path = this -> shared_directory + "/" + filename;

        if(filesize == 0)
        {
            log << "Tracker file for \"" + filename + "\" reports a filesize of 0." << endl;
            return false;
        }

        // Resume support: a partially downloaded copy keeps its bytes, so the
        // download continues from the first missing byte instead of restarting
        unsigned long long have = 0;
        {
            std::error_code ec;
            if(filesystem::exists(dest_path, ec))
                have = (unsigned long long)filesystem::file_size(dest_path, ec);
        }
        if(have >= filesize)
            return true; // already fully downloaded
        if(have > 0)
            log << "Resuming \"" + filename + "\" from byte " + to_string(have) << endl;

        // -- Step 1: divide the missing bytes into segments, chosen sequentially.
        //            Segments whose part file survived an interrupted download
        //            are kept, so only the remaining bytes are downloaded --
        vector<file_segment_info> segments;   // segments still to download
        vector<file_segment_info> all_needed; // every segment from the resume floor to the end
        for(size_t start = have; start < filesize; start += SEGMENT_SIZE)
        {
            file_segment_info segment{
                filename,
                start,
                min(start + SEGMENT_SIZE, filesize)
            };
            all_needed.push_back(segment);

            std::error_code ec;
            if(filesystem::exists(this -> get_part_path(segment), ec)
                && filesystem::file_size(this -> get_part_path(segment), ec) == segment.total_bytes())
                continue; // this segment already survived a previous download attempt

            segments.push_back(segment);
        }

        if(!segments.empty())
        {
        // -- Step 2: sort the listed peers by timestamp (newest first, per the specification) --
        vector<PeerInfo> peers = this -> file_info.get_peers();
        sort(peers.begin(), peers.end(),
             [](const PeerInfo& a, const PeerInfo& b) { return a.time_stamp > b.time_stamp; });

        if(peers.empty())
        {
            log << "Tracker file for \"" + filename + "\" lists no peers." << endl;
            return false;
        }

        // -- Step 3: assign each segment to a peer that covers it (mutually exclusive).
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

        // -- Step 4: download the segment groups concurrently, one thread per peer --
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

        // -- Step 5: retry failed segments sequentially, against every covering peer (newest first) --
        size_t retries_without_progress = 0;
        while(!failed_segments.empty() && retries_without_progress < 2)
        {
            vector<file_segment_info> retry_segments;
            failed_mutex.lock();
            retry_segments.swap(failed_segments);
            failed_mutex.unlock();

            size_t recovered = 0;
            for(const file_segment_info& segment : retry_segments)
            {
                bool downloaded = false;
                for(const PeerInfo& peer : peers)
                {
                    sockaddr_in peer_addr;
                    if(!try_create_socket_address((uint16_t)peer.port, peer.addr, &peer_addr, nullptr))
                        continue;

                    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
                    if(sockfd < 0)
                        continue;
                    if(connect(sockfd, (sockaddr*)&peer_addr, sizeof(peer_addr)) < 0)
                    {
                        close(sockfd);
                        continue;
                    }

                    downloaded = this -> try_download_segment(sockfd, segment);
                    close(sockfd);
                    if(downloaded)
                        break;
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

            retries_without_progress = (recovered == 0) ? retries_without_progress + 1 : 0;
        }

        if(!failed_segments.empty())
        {
            // The part files and the cached tracker file are kept so a later attempt resumes
            log << "Download of \"" + filename + "\" incomplete; " + to_string(failed_segments.size()) + " segment(s) could not be downloaded." << endl;
            return false;
        }
        } // end if(!segments.empty())

        // -- Step 6: merge the segment part files now that the download threads have terminated --
        ofstream dest(dest_path, ios::binary | ios::app);
        if(!dest.is_open())
        {
            log << "Could not open \"" + dest_path + "\" for merging." << endl;
            return false;
        }

        for(const file_segment_info& segment : all_needed)
        {
            string part_path = this -> get_part_path(segment);
            ifstream part(part_path, ios::binary);
            if(!part.is_open())
            {
                dest.close();
                return false;
            }
            dest << part.rdbuf();
            part.close();
            filesystem::remove(part_path);
        }
        dest.close();

        return filesystem::file_size(dest_path) == filesize;
    }

    ///
    void MTFileAssembler::download_segments_from_peer(PeerInfo peer, vector<file_segment_info> segments,
                                                      vector<file_segment_info>& failed_segments, mutex& failed_mutex)
    {
        string peer_str = peer.addr + ":" + to_string(peer.port);

        sockaddr_in peer_addr;
        if(!try_create_socket_address((uint16_t)peer.port, peer.addr, &peer_addr, nullptr))
        {
            log << "Peer entry " + peer_str + " has an invalid address; skipping." << endl;
            failed_mutex.lock();
            failed_segments.insert(failed_segments.end(), segments.begin(), segments.end());
            failed_mutex.unlock();
            return;
        }

        int sockfd = socket(AF_INET, SOCK_STREAM, 0);
        if(sockfd < 0 || connect(sockfd, (sockaddr*)&peer_addr, sizeof(peer_addr)) < 0)
        {
            // The tracker data may be stale; a failed attempt moves the segments to the retry pass
            log << "Could not reach peer " + peer_str + "; its " + to_string(segments.size()) + " segment(s) will be retried." << endl;
            if(sockfd >= 0)
                close(sockfd);
            failed_mutex.lock();
            failed_segments.insert(failed_segments.end(), segments.begin(), segments.end());
            failed_mutex.unlock();
            return;
        }

        for(const file_segment_info& segment : segments)
        {
            if(!this -> try_download_segment(sockfd, segment))
            {
                failed_mutex.lock();
                failed_segments.push_back(segment);
                failed_mutex.unlock();
            }
        }

        close(sockfd);
    }

    ///
    bool MTFileAssembler::try_download_segment(int sockfd, const file_segment_info& segment)
    {
        ofstream part_file(this -> get_part_path(segment), ios::binary | ios::trunc);
        if(!part_file.is_open())
            return false;

        size_t current_byte = segment.start_byte;
        file_segment_position position(segment, current_byte);

        while(true)
        {
            // Chunk requests strictly respect the specification's 1024-byte maximum chunk size
            size_t chunk_end = position.get_chunk_end();
            string request = "<GET " + segment.filename + " " + to_string(current_byte) + " " + to_string(chunk_end) + ">\n";
            if(send_string(sockfd, request) <= 0)
            {
                part_file.close();
                return false;
            }

            size_t expected = chunk_end - current_byte;

            // Peek at the reply: an error line starts with '<'; a chunk reply is raw file bytes
            char peekbuf[2] = {'\0'};
            ssize_t peeked = recv(sockfd, peekbuf, 1, MSG_PEEK);
            if(peeked <= 0)
            {
                part_file.close();
                return false;
            }
            if(peekbuf[0] == '<') // error reply, e.g. <GET fail> or <GET invalid>
            {
                char errbuf[64] = {'\0'};
                recv(sockfd, errbuf, sizeof(errbuf) - 1, 0);
                _debug_print("Chunk request refused: " + string(errbuf));
                part_file.close();
                return false;
            }

            // Read exactly the expected number of chunk bytes (TCP may deliver the chunk in pieces)
            vector<char> chunk(expected);
            size_t received = 0;
            while(received < expected)
            {
                ssize_t n = recv(sockfd, chunk.data() + received, expected - received, 0);
                if(n <= 0)
                    break;
                received += (size_t)n;
            }
            if(received != expected)
            {
                part_file.close();
                return false;
            }

            part_file.write(chunk.data(), received);
            part_file.flush();

            log << "downloading " + to_string(current_byte) + " to " + to_string(chunk_end) + " bytes of " + segment.filename << endl;

            if(!position.try_move_one_chunk())
                break; // the end of the segment has been reached
        }

        part_file.close();
        return true;
    }
}
