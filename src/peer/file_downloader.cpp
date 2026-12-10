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

#include <filesystem>
#include <optional>
#include <sstream>
#include <string>

using namespace std;
using namespace filesystem;

using FileSegmentWorker = peer_to_peer::MTFAPeerManager::FileSegmentWorker;

namespace peer_to_peer
{
    ///
    MTFAPeerManager::MTFAPeerManager(TRACKER_SENDER sender, MTFileDownloader* owner) :
        PeerManager(MAX_CONCURRENT_PEER_REQUESTS, PeerManager::DEFAULT_PEER_MANAGE_DELAY),
        owner(owner),
        sender(sender)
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
        return segment_info.get_shared_path(shared_directory) +
                "_" + to_string(segment_info.start_byte) +
                "_" + to_string(segment_info.end_byte) + ".segment";
    }

    ///
    string get_segment_filename(file_segment_info&& segment_info, const string& shared_directory)
    {
        return segment_info.get_shared_path(shared_directory) +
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
        this -> try_set_fstream(0, this -> segment_position.get_chunk_end());
    }

    ///
    FileSegmentWorker::~FileSegmentWorker()
    {
        if(this -> segment_state.fstr != nullptr && this -> segment_state.fstr -> is_open())
            this -> segment_state.fstr -> close();
    }

    ///
    bool FileSegmentWorker::is_open() { _debug_print("Testing for file stream opening..."); return this -> segment_state.fstr != nullptr && this -> segment_state.fstr -> is_open(); }

    ///
    bool FileSegmentWorker::init_worker()
    { 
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

        _debug_print("Attempting to write chunk to file...");

        if(!this -> segment_state.try_write_chunk(this -> last_bytes))
        {
            this -> shutdown_reason = worker_shutdown_reason::SELF_FINISHED_BAD;
            return false;
        }

        if(!this -> segment_position.try_move_one_chunk())
        {
            this -> shutdown_reason = worker_shutdown_reason::SELF_FINISHED_GOOD;
            return false;
        }

        if(!this -> try_set_fstream(this -> segment_position.current_byte, this -> segment_position.get_chunk_end()))
        {
            this -> shutdown_reason = worker_shutdown_reason::SELF_FINISHED_BAD;
            return false;
        }

        return this -> try_request_next_chunk();
    }

    ///
    void FileSegmentWorker::handle_shutdown()
    {
        if(this -> segment_state.fstr != nullptr && this -> segment_state.fstr -> is_open())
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
            if(this -> segment_state.fstr != nullptr && this -> segment_state.fstr -> is_open())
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
        }, this -> get_manager() -> owner->shared_directory);

        ofstream* new_fstr = new ofstream(fname);
        if(!new_fstr -> is_open())
        {
            // Oh no
            delete new_fstr;
            return false;
        }

        if(this -> segment_state.fstr != nullptr && this -> segment_state.fstr -> is_open())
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
    MTFileDownloader::MTFileDownloader(TrackerFile& file_info, const string& shared_directory) :
        file_info(file_info),
        shared_directory(shared_directory),
        peer_manager(nullptr)
    {}

    ///
    MTFileDownloader::~MTFileDownloader()
    {
        if(this -> peer_manager != nullptr)
            delete this -> peer_manager;

        wait_and_dispose_thread(this -> assembly_thread);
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
        if(this -> assembly_thread != nullptr)
            return true;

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

        size_t byte_coverage_start = 0;
        size_t byte_coverage_end = 0;

        bool covered_any_ground;
        bool covers_new_ground;
        bool covered_all_ground;
        
        for(int i = 0; i < peers.size(); i ++)
        {
            const PeerInfo& peer = peers[i];
            covers_new_ground = false;
            size_t start_byte = peer.start_byte;
            size_t end_byte = peer.end_byte;
            
            if(start_byte < byte_coverage_start)
            {
                byte_coverage_start = start_byte;
                covers_new_ground = true;
            }
            if(end_byte > byte_coverage_end)
            {
                byte_coverage_end = end_byte;
                covers_new_ground = true;
            }
            
            if(covers_new_ground)
            {
                file_segment_info segment_info = file_segment_info{
                    this -> file_info.get_filename(),
                    start_byte,
                    end_byte
                };

                if(!this -> peer_manager -> try_open_segment_peer_connection(peer.net_identity.as_socket_address(), segment_info))
                    continue;
                
                segments.push_back(segment_candidate{
                    peer.net_identity,
                    start_byte,
                    end_byte
                });

                covered_any_ground = true;
                covered_all_ground = (byte_coverage_start == 0 && byte_coverage_end == this -> file_info.get_filesize());
            }

            if(covered_all_ground)
                break;
        }

        if(!covered_any_ground)
        {
            delete this -> peer_manager;
            this -> peer_manager = nullptr;
            return false;
        }

        // -- End peer selection algorithm --

        //this -> assembly_thread = new thread(&MTFileDownloader::assemble_file, this);
        //this -> assembly_thread -> detach();

        return true;
    }

    ///
    void MTFileDownloader::assemble_file()
    {
        vector<pair<size_t, size_t>> segments_found;

        while(this -> peer_manager -> get_worker_count() > 0 && !segments_found.empty())
        {
            this_thread::sleep_for(1ms);
            segments_found.clear();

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
                    }
                }

                if(!start_byte.has_value() || !end_byte.has_value())
                    continue;

                if(filename_str.substr(0, i) != this -> file_info.get_filename())
                    continue;
                
                segments_found.push_back(pair<size_t, size_t>(start_byte.value(), end_byte.value()));

            next_file: ;
            }

            // TODO: Combine segments
            for(pair<size_t, size_t> segment_range : segments_found)
            {
                _debug_print("Found segment: " + to_string(segment_range.first) + "-" + to_string(segment_range.second));
                
            }
        }

        delete this -> peer_manager;
        this -> peer_manager = nullptr;
    }

    ///
    bool MTFileDownloader::is_file_finished()
    {
        string complete_filename = this -> file_info.get_filename();
        if(!this -> shared_directory.empty())
            complete_filename = this -> shared_directory + "/" + complete_filename;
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
            return this -> peer_manager -> get_worker_count() > 0;
        }

        return false;
    }
}