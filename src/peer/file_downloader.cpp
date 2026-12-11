#include "file_downloader.hpp"

#include "util/networking/file_segmentation.hpp"
#include "util/networking/misc.hpp"
#include "util/networking/peer_manager.hpp"
#include "util/networking/peer_worker.hpp"
#include "util/protocol/commands.hpp"
#include "util/protocol/tracker_files.hpp"
#include "util/core.hpp"
#include "util/md5.hpp"
#include "util/misc.hpp"
#include "util/strings.hpp"

#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <unistd.h>

using namespace std;
using namespace filesystem;

using FileSegmentWorker = peer_to_peer::MTFAPeerManager::FileSegmentWorker;

namespace peer_to_peer
{
    ///
    MTFAPeerManager::MTFAPeerManager(MTFileDownloader* owner) :
        PeerManager(MAX_CONCURRENT_PEER_REQUESTS, PeerManager::DEFAULT_PEER_MANAGE_DELAY),
        owner(owner)
    {}

    ///
    op_result MTFAPeerManager::try_open_segment_peer_connection(sockaddr_in peer_ipv4, const file_segment_info& segment_info)
    {
        return this -> try_open_peer_connection(peer_ipv4, optional<void*>((void*)&segment_info), false);
    }

    ///
    PeerManager::PeerWorker* MTFAPeerManager::create_new_worker(int peer_fd, sockaddr_in peer_ipv4, optional<void*> data)
    {
        if(!data.has_value())
            return nullptr;

        file_segment_info* segment_info = (file_segment_info*)data.value();

        // Off-chance check for the passed data not being a file_segment_info
        if(segment_info -> start_byte > segment_info -> end_byte)
            return nullptr;

        return new FileSegmentWorker(
            this,
            peer_fd,
            peer_ipv4,
            *segment_info
        );
    }

    ///
    string get_segment_filename(const file_segment_info& segment_info, const string& shared_directory)
    {
        return concat_directory(shared_directory, segment_info.filename) +
                "_" + to_string(segment_info.start_byte) +
                "_" + to_string(segment_info.end_byte) + ".segment";
    }

    ///
    string get_segment_filename(file_segment_info&& segment_info, const string& shared_directory)
    {
        return concat_directory(shared_directory, segment_info.filename) +
                "_" + to_string(segment_info.start_byte) +
                "_" + to_string(segment_info.end_byte) + ".segment";
    }

    ///
    FileSegmentWorker::FileSegmentWorker(MTFAPeerManager* manager, const int peer_fd, const sockaddr_in& peer_ipv4, file_segment_info segment_info) :
        PeerWorker(manager, peer_fd, peer_ipv4, PeerWorker::DEFAULT_WORK_RATE, true, 0),
        segment_filename(get_segment_filename(segment_info, manager -> owner -> shared_directory)),
        segment_state(peer_fd, nullptr, &this -> last_bytes),
        current_byte(0),
        get_command(command_instance{COMMAND_GET, vector<string>{
            segment_info.filename,
            "0",
            "0"
        }}),
        file_lock(),
        segment_info(segment_info),
        segment_position(this -> segment_info, this -> current_byte)
    {
        
    }

    ///
    FileSegmentWorker::~FileSegmentWorker()
    {
        if(this -> is_open())
        {
            this -> segment_state.fstr -> close();
            delete this -> segment_state.fstr;
        }
    }

    ///
    bool FileSegmentWorker::is_open() {
        _debug_print("File stream exists? " + string(this -> segment_state.fstr != nullptr ? "yes" : "no"));
        if(this -> segment_state.fstr != nullptr)
        {
            _debug_print("File stream is good? " + string(this -> segment_state.fstr->good() ? "yes" : "no"));
            _debug_print("File stream is open? " + string(this -> segment_state.fstr->is_open() ? "yes" : "no"));
        }
        return this -> segment_state.fstr != nullptr && 
                this -> segment_state.fstr -> good() &&
                this -> segment_state.fstr -> is_open(); 
    }

    ///
    bool FileSegmentWorker::init_worker()
    { 
        
        this -> try_set_fstream(0, this -> segment_position.get_chunk_end());
        if(!this -> is_open())
        {
            return false;
        }
        //this -> dest_file.seekp(this -> segment_info.start_byte);

        // Send the first chunk request
        _debug_print("Sending first chunk request to peer " + this -> peer_id.as_string() + "...");
        if(!this -> try_request_next_chunk())
            return false;

        return true;
    }

    ///
    bool FileSegmentWorker::work_iterate()
    {
        this -> segment_state.clear_buffer();
        op_result received = this -> segment_state.try_receive_chunk();
        if(!received)
        {
            this -> shutdown_reason = received.error_code == 0 ? worker_shutdown_reason::SELF_NO_MESSAGE
                                                               : worker_shutdown_reason::SELF_RECEPTION_ERROR;
            this -> error_code = received.error_code;
            return false;
        }

        if(!this -> segment_state.try_write_chunk(this -> last_bytes))
        {
            _debug_print("Failed to write chunk.");
            this -> shutdown_reason = worker_shutdown_reason::SELF_FINISHED_BAD;
            return false;
        }

        if(!this -> segment_position.try_move_one_chunk())
        {
            _debug_print("Failed to move one chunk.");
            this -> shutdown_reason = worker_shutdown_reason::SELF_FINISHED_GOOD;
            return false;
        }

        if(!this -> try_set_fstream(this -> segment_position.current_byte, this -> segment_position.get_chunk_end()))
        {
            _debug_print("Failed to open filestream for chunk.");
            this -> shutdown_reason = worker_shutdown_reason::SELF_FINISHED_BAD;
            return false;
        }

        return this -> try_request_next_chunk();
    }

    ///
    void FileSegmentWorker::handle_shutdown()
    {
        if(this -> is_open())
            this -> segment_state.fstr -> close();

        if(exists(this -> segment_filename))
        {
            if(this -> segment_position.current_byte > 0)
            {
                // Salvage what remains of the segment
                this -> segment_info.end_byte = this -> segment_position.get_chunk_end();
                rename(
                    this -> segment_filename,
                    get_segment_filename(
                        this -> segment_info,
                        this -> get_manager() -> owner -> shared_directory
                    )
                );
            }
            else
            {
                // Nothing to save
                remove(this -> segment_filename);
            }
        }

        if(this -> shutdown_reason != worker_shutdown_reason::SELF_FINISHED_GOOD)
        {
            if(this -> segment_state.fstr != nullptr && this -> segment_state.fstr -> good())
                this -> segment_state.fstr -> close();

            // Delete segment since it is not completed
            if(exists(this -> segment_filename)) {
                remove(this -> segment_filename);
            }

            _debug_print(
                "Failed to download segment " + 
                to_string(this -> segment_info.start_byte) +
                " to " + to_string(this -> segment_info.end_byte) +
                " of file " + this -> segment_info.filename +
                " from peer " + this -> peer_id.as_string() + ". Reason: " +
                to_string(this -> shutdown_reason) 
            );

            if(this -> error_code != 0)
            {
                _debug_print("Error code was: " + to_string(this -> error_code));
            }
        }
        else 
        {
            _debug_print(
                "Successfully downloaded segment " + 
                to_string(this -> segment_info.start_byte) +
                " to " + to_string(this -> segment_info.end_byte) +
                " of file " + this -> segment_info.filename +
                " from peer " + this -> peer_id.as_string() + "."
            );
        }
    }

    ///
    bool FileSegmentWorker::try_set_fstream(size_t start_byte, size_t end_byte)
    {
        string fname = get_segment_filename(file_segment_info{
            this -> segment_info.filename,
            start_byte,
            end_byte
        }, this -> get_manager() -> owner -> shared_directory);

        ofstream* new_fstr = new ofstream(fname);
        if(!new_fstr -> is_open())
        {
            // Oh no
            _debug_print("Could not open " + fname + " for writing.");
            return false;
        }

        if(this -> segment_state.fstr != nullptr && this -> segment_state.fstr -> good() && this -> segment_state.fstr -> is_open())
        {
            this -> segment_state.fstr -> close();
            delete this -> segment_state.fstr;
        }

        this -> segment_state.fstr = new_fstr;
        return true;
    }

    ///
    op_result FileSegmentWorker::try_request_next_chunk()
    {
        this -> command_writer.str(string());
        this -> get_command.arguments[1] = to_string(this -> current_byte);
        this -> get_command.arguments[2] = to_string(this -> segment_position.get_chunk_end());
        this -> get_command.try_write_to(this -> command_writer);
        
        op_result result = op_result::from_boolean(send_string(
            this -> get_peer_socket_fd(),
            this -> command_writer.str()
        ) > 0);

        if(result.has_errno()) {
            this -> error_code = result.error_code;
            _debug_print("Failed to send command: " + to_string(errno));
        }
        
        return result;
    }

    ///
    MTFileDownloader::MTFileDownloader(TrackerFile file_info, const string& shared_directory) :
        file_info(file_info),
        assembly_complete(true),
        shared_directory(shared_directory),
        peer_manager(nullptr)
    {}

    ///
    MTFileDownloader::~MTFileDownloader()
    {
        checked_delete(this -> peer_manager);
    }

    /**
     * A possible peer to connect to for a given segment
     */
    struct segment_candidate
    {
        /// The IP address and port of the peer
        peer_identity address;

        /// The start byte of the segment
        size_t start_byte;

        /// The end byte of the segment
        size_t end_byte;
    };

    ///
    bool MTFileDownloader::start_download()
    {
        if(this -> is_file_finished())
            return false;

        this -> peer_manager = new MTFAPeerManager(this);

        vector<PeerInfo> peers = this -> file_info.get_peers();

        // Sort by newest timestamp
        bool order_changed;
        do
        {
            order_changed = false;
            for(int i = 1; i < peers.size(); i ++)
            {
                PeerInfo& previous = peers[i-1];
                PeerInfo& current = peers[i];
                if(previous.time_stamp < current.time_stamp)
                {
                    PeerInfo swap = previous;
                    previous = current;
                    current = swap;

                    order_changed = true;
                }
            }
        }
        while(order_changed);

        vector<segment_candidate> segments;
        this -> peer_manager -> start_managing();
        
        // -- Begin peer selection algorithm --

        map<pair<size_t, size_t>, peer_identity> segment_assignees;

        optional<size_t> byte_coverage_start = 0;
        optional<size_t> byte_coverage_end = 0;
        
        for(int i = 0; i < peers.size(); i ++)
        {
            const PeerInfo& peer = peers[i];
            pair<size_t, size_t> byte_range(peer.start_byte, peer.end_byte);

            if(segment_assignees.find(byte_range) == segment_assignees.end())
            {
                file_segment_info segment_info = file_segment_info{
                    this -> file_info.get_filename(),
                    peer.start_byte,
                    peer.end_byte
                };

                if(!this -> peer_manager -> try_open_segment_peer_connection(peer.net_identity.as_socket_address(), segment_info))
                    continue;
                
                segments.push_back(segment_candidate{
                    peer.net_identity,
                    peer.start_byte,
                    peer.end_byte
                });

                byte_coverage_start = segment_info.start_byte;
                byte_coverage_end = segment_info.end_byte;
            }

            if(byte_coverage_start.has_value() && byte_coverage_end.has_value())
            {
                if(byte_coverage_start == 0 && byte_coverage_end == this -> file_info.get_filesize())
                    break;
            }
        }

        return true;
    }

    ///
    string MTFileDownloader::get_temp_segment_filename(size_t start_byte, size_t end_byte)
    {
        return get_segment_filename(file_segment_info{
            this -> file_info.get_filename(),
            start_byte,
            end_byte
        }, this -> shared_directory);
    }

    /**
     * Transfers a chunk from a factor segment filestream to the product segment filestream
     * @param buffer The buffer to store the characters read from the factor segment's file stream in
     * @param in_str The factor segment's input filestream
     * @param out_str The factor segment's output filestream
     * @param pos The position relative to the file the segment is for
     * @param segment_start The start byte (within the whole file) of the factor segment
     * @param segment_end The end byte (within the whole file) of the factor segment
     * @return true if the chunk transferal was successful; otherwise, false
     */
    bool transfer_chunk(char buffer[], istream& in_str, ostream& out_str, file_segment_position& pos, const size_t& segment_start, const size_t& segment_end)
    {
        size_t read_size = MAX_CHUNK_SIZE;
        size_t write_start_at = 0;

        if(pos.current_byte < segment_start)
            write_start_at = segment_start - pos.current_byte; // Wait until passing diff bytes to start reading from segment_a
        if(pos.get_chunk_end() > segment_end)
            read_size = segment_end - (pos.current_byte + write_start_at);

        if(write_start_at + read_size <= MAX_CHUNK_SIZE)
        {
            in_str.read(buffer + write_start_at, read_size);
            if(in_str.bad())
                return false;

            auto pos2 = out_str.tellp();
            out_str.write(buffer, read_size);
            pos2 = out_str.tellp();
            out_str.seekp(pos.current_byte); // Reset position so that other factor segments may write in the same chunk
            pos2 = out_str.tellp();
            
            if(out_str.bad())
                return false;
        }

        return true;
    }

    ///
    void MTFileDownloader::assemble_file()
    {
        vector<pair<size_t, size_t>> segments_found;
        bool segment_changed = true;
        assembly_complete = false;

        while((this -> peer_manager != nullptr && this -> peer_manager -> get_worker_count() > 0))
        {
            // Wait for segments to finish downloading...
            this_thread::sleep_for(5ms);
        }

        while(segment_changed)
        {
            this_thread::sleep_for(1ms);
            segments_found.clear();
            segment_changed = false;

            // https://www.geeksforgeeks.org/cpp/cpp-program-to-get-the-list-of-files-in-a-directory/
            for(const directory_entry& entry : directory_iterator(this -> shared_directory))
            {
                if(entry.is_directory())
                    continue;

                path found_file = entry.path();
                if(!found_file.has_extension() || found_file.extension() != ".segment")
                    continue;

                string filename_str = string(found_file.filename());
                string byte_str_buffer = "";
                optional<size_t> end_byte = nullopt;
                optional<size_t> start_byte = nullopt;
                int i = filename_str.length();
                for(; i >= 0; i --)
                {
                    char c = filename_str[i];
                    if(isdigit(c))
                        byte_str_buffer = c + byte_str_buffer;
                    else if(c == '_')
                    {
                        char* endptr = NULL;
                        errno = 0;
                        size_t byte_val = strtoul(byte_str_buffer.c_str(), &endptr, 10);
                        if(errno != 0)
                            goto next_file;

                        if(end_byte.has_value())
                        {
                            start_byte = byte_val;
                            break;
                        }
                        else
                            end_byte = byte_val;

                        byte_str_buffer = "";
                    }
                }

                if(!start_byte.has_value() || !end_byte.has_value())
                    continue;

                if(filename_str.substr(0, i) != this -> file_info.get_filename())
                    continue;
                
                segments_found.push_back(pair<size_t, size_t>(start_byte.value(), end_byte.value()));

            next_file: ;
            }

            for(int i = 0; i < segments_found.size(); i ++)
            {
                pair<size_t, size_t> segment_a = segments_found[i];
                string segment_a_fname = get_temp_segment_filename(segment_a.first, segment_a.second);
                for(int j = 0; j < segments_found.size(); j ++)
                {
                    if(i == j)
                        continue;

                    pair<size_t, size_t> segment_b = segments_found[j];
                    string segment_b_fname = get_temp_segment_filename(segment_b.first, segment_b.second);
                    
                    // Gap exists between two segments; cannot combine at this time
                    if(segment_a.second < segment_b.first || segment_b.second < segment_a.first)
                        continue;

                    pair<size_t, size_t> combined_segment(min(segment_a.first, segment_b.first), max(segment_a.first, segment_b.second));

                    // Ensure that one segment isn't just a subset of another before attempting to combine the two
                    if(combined_segment.first == segment_a.first && combined_segment.second == segment_a.second)
                    {
                        remove(segment_b_fname);
                        segment_changed = true;
                        continue;
                    }
                    else if(combined_segment.first == segment_b.first && combined_segment.second == segment_b.second)
                    {
                        remove(segment_a_fname);
                        segment_changed = true;
                        continue;
                    }

                    string combined_segment_fname = get_temp_segment_filename(combined_segment.first, combined_segment.second);

                    _debug_print("Attempting combination of '" + segment_a_fname + "' and '" + segment_b_fname + "' into '" + combined_segment_fname + "'...");

                    // Start over
                    if(exists(combined_segment_fname))
                        remove(combined_segment_fname);

                    char cwd_buffer[MAX_MESSAGE_BUFFER_SIZE];
                    getcwd(cwd_buffer, MAX_MESSAGE_BUFFER_SIZE);
                    string combine_command = string(cwd_buffer, MAX_MESSAGE_BUFFER_SIZE) + "cat " + segment_a_fname + " " + segment_b_fname + " > " + combined_segment_fname;

                    // Only delete old segment files if everything went right
                    // Baran suggested this hack since my original code wouldn't work correctly
                    if(system(combine_command.c_str()) == 0)
                    {
                        this_thread::sleep_for(10ms);
                        remove(segment_a_fname);
                        remove(segment_b_fname);
                        
                        _debug_print("Successfully created combined segment '" + combined_segment_fname + "'.");
                        segment_changed = true;
                        break;
                    }
                    else {
                        _debug_print("Failed to create combined segment '" + combined_segment_fname + "'.");
                    }

                    //ofstream combined_segment_str(combined_segment_fname);
                    //ifstream segment_a_str(segment_a_fname);
                    //ifstream segment_b_str(segment_a_fname);
//
                    //if(combined_segment_str.is_open() && segment_a_str.is_open() && segment_b_str.is_open())
                    //{
                    //    char hold_buffer[MAX_CHUNK_SIZE];
                    //    size_t current_byte;
                    //    file_segment_position pos(file_segment_info{
                    //        string(),
                    //        combined_segment.first,
                    //        combined_segment.second
                    //    }, current_byte);
                    //    current_byte = pos.info.start_byte;
//
                    //    bool good = true;
                    //    do
                    //    {
                    //        combined_segment_str.seekp(pos.current_byte);
                    //        fill_n(hold_buffer, MAX_CHUNK_SIZE, '\0');
                    //        if(current_byte < segment_a.second && (
                    //            (current_byte >= segment_a.first && segment_a.first < MAX_CHUNK_SIZE) ||
                    //            (current_byte >= segment_a.first - MAX_CHUNK_SIZE)
                    //        ))
                    //        {
                    //            good = transfer_chunk(
                    //                hold_buffer,
                    //                segment_a_str,
                    //                combined_segment_str,
                    //                pos,
                    //                segment_a.first,
                    //                segment_a.second
                    //            );
//
                    //            if(!good)
                    //                break;
                    //        }
                    //        if(current_byte < segment_b.second && (
                    //            (current_byte >= segment_b.first && segment_b.first < MAX_CHUNK_SIZE) ||
                    //            (current_byte >= segment_b.first - MAX_CHUNK_SIZE)
                    //        ))
                    //        {
                    //            good = transfer_chunk(
                    //                hold_buffer,
                    //                segment_b_str,
                    //                combined_segment_str,
                    //                pos,
                    //                segment_b.first,
                    //                segment_b.second
                    //            );
//
                    //            if(!good)
                    //                break;
                    //        }
//
                    //        auto pos2 = combined_segment_str.tellp();
                    //        pos2 = combined_segment_str.tellp();
                    //    }
                    //    while (pos.try_move_one_chunk());
                    //    
                    //    segment_a_str.close();
                    //    segment_b_str.close();

                        
                    //}
                    //else {
                    //    _debug_print("Could not open one of the filestreams for writing...");
                    //}

                    //if(combined_segment_str.is_open())
                    //    combined_segment_str.close();
//
                    //if(segment_a_str.is_open())
                    //    segment_a_str.close();
//
                    //if(segment_b_str.is_open())
                    //    segment_b_str.close();
                    
                    continue;
                }
            }
        }

        checked_delete(this -> peer_manager);
        assembly_complete = true;
    }

    ///
    bool MTFileDownloader::is_file_finished()
    {
        string complete_filename = concat_directory(this -> shared_directory, this -> file_info.get_filename());
        if(!exists(complete_filename))
            return false;

        optional<string> downloaded_hash = md5_of_file(complete_filename);
        if(!downloaded_hash.has_value())
            return false;

        return this -> file_info.get_md5() == downloaded_hash;
    }

    ///
    bool MTFileDownloader::is_working()
    {
        if(this -> peer_manager != nullptr)
        {
            if(this -> peer_manager -> get_worker_count() > 0)
                return true;
        }

        return !this -> assembly_complete;
    }
}