#include "peer.hpp"

#include "peer/file_request.hpp"
#include "peer/peer_server.hpp"
#include "util/networking/misc.hpp"
#include "util/protocol/commands.hpp"
#include "util/protocol/tracker_files.hpp"
#include "util/md5.hpp"
#include "util/misc.hpp"
#include "util/strings.hpp"

// C++ Standard Library
#include <cstring>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>

// Unix Specification
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

using namespace std;

namespace peer_to_peer
{
    /// Logs errors from the peer sharing server's listening thread
    static void on_share_listen_error(int error_code, bool fatal)
    {
        if(fatal)
            cerr << "The peer sharing server stopped listening. Error code: " << error_code << endl;
        else
            _debug_print("A peer connection attempt failed. Error code: " + to_string(error_code));
    }

    ///
    /// Determines whether a tracker server reply is a routine acknowledgement that needs no attention:
    /// a successful createtracker/updatetracker, or a line of a LIST reply. In demonstration mode
    /// these replies are not displayed, so the screen shows only the events the demonstration lists.
    /// @param line The reply line, without its line ending
    /// @return true if the reply is a routine success acknowledgement; otherwise, false
    static bool is_routine_reply(const string& line)
    {
        static const string SUCC_ENDING = " succ>";
        if(line.compare(0, 15, "<updatetracker ") == 0
            && line.size() > SUCC_ENDING.size()
            && line.compare(line.size() - SUCC_ENDING.size(), SUCC_ENDING.size(), SUCC_ENDING) == 0)
            return true;
        if(line == "<createtracker succ>")
            return true;
        if(line.compare(0, 9, "<REP LIST") == 0) // "<REP LIST X>" and "<REP LIST END>"
            return true;
        if(line.size() > 1 && line[0] == CH_COMMAND_OPEN && isdigit((unsigned char)line[1])) // "<1 filename size md5>"
            return true;
        return false;
    }

    ///
    Peer::Peer()
    {
        sockaddr_in default_addr;
        try_create_socket_address(
            TRACKER_PORT,
            nullopt,
            &default_addr,
            nullptr
        );

        this -> client_config = PeerClientConfig{
            default_addr,
            DEFAULT_UPDATE_INTERVAL_SECONDS
        };
        this -> init_members();
    }

    ///
    Peer::Peer(PeerClientConfig clientConfig)
    {
        this -> client_config = clientConfig;
        this -> init_members();
    }

    // Private helper factoring out the shared member initialization of both constructors
    void Peer::init_members()
    {
        this -> server_config = nullopt;
        this -> share_manager = nullptr;
        this -> tracker_socket_fd = -1;
        this -> tracker_listener = nullptr;
        this -> actively_listening = false;
        this -> collecting_rep_get = false;
        this -> update_thread = nullptr;
        this -> peer_prefix = this -> client_config.peer_id.empty() ? ""
                              : "Peer" + this -> client_config.peer_id + " ";
        this -> killswitch.store(false);
        this -> update_killswitch.store(false);
    }

    ///
    bool Peer::demo_mode() const { return !this -> client_config.peer_id.empty(); }

    ///
    string Peer::id_prefix() const { return this -> peer_prefix; }

    ///
    string Peer::peer_id() const { return this -> client_config.peer_id; }

    ///
    void Peer::announce_prefix(const string& filename, unsigned long long end_byte)
    {
        // Only peers that serve files can announce their partial shares
        if(!this -> server_config.has_value() || this -> own_ip.empty())
            return;

        // Never blocking: a slow tracker link must not hold up the download that just completed a segment
        this -> try_announce_to_tracker(
            "<updatetracker " + filename + " 0 " + to_string(end_byte)
            + " " + this -> own_ip + " " + to_string(this -> server_config -> port) + ">\n");
    }

    ///
    void Peer::try_announce_to_tracker(const string& message)
    {
        // Another thread sending (it may be blocked on a slow link): this announcement is dropped
        unique_lock<mutex> guard(this -> tracker_send_mutex, try_to_lock);
        if(!guard.owns_lock())
            return;

        int sockfd = this -> tracker_socket_fd;
        if(sockfd < 0)
            return;

        // Bytes still waiting in the socket's send queue: the previous announcement has not
        // left for the tracker server yet, so the link is congested and this one is dropped
        int queued = 0;
        if(ioctl(sockfd, SIOCOUTQ, &queued) != 0 || queued > 0)
        {
            _debug_print("Announcement to the tracker server dropped (link busy).");
            return;
        }

        // With an empty queue the short message is accepted in full without blocking
        ssize_t sent = send(sockfd, message.c_str(), message.length(), MSG_NOSIGNAL | MSG_DONTWAIT);
        if(sent < 0)
            _debug_print("Announcement to the tracker server failed. Error code " + to_string(errno) + ".");
    }

    ///
    Peer::~Peer()
    {
        this -> close_peer();
    }

    ///
    void Peer::listen_to_tracker()
    {
        _debug_print("Tracker listening thread started.");
        this -> actively_listening = true;

        char buf[MAX_MESSAGE_BUFFER_SIZE];
        string data; // reply bytes accumulate here; complete lines are processed one by one
        bool terminated = false;
        while(!(this -> killswitch.load()) && !terminated)
        {
            this_thread::sleep_for(TRACKER_LISTEN_DELAY);

            int error_code;
            receive_result str_result = try_receive_string(this -> tracker_socket_fd, buf, MAX_MESSAGE_BUFFER_SIZE, nullptr, &error_code);
            if(str_result == receive_result::NO_BYTES)
            {
                _debug_print("Connection suddenly terminated.");
                break;
            }
            else if(str_result == receive_result::ERROR)
            {
                _debug_print("Connection suddenly terminated with error code '" + to_string(error_code) + "'.");
                break;
            }

            data += string(buf);

            size_t line_end;
            while((line_end = data.find('\n')) != string::npos)
            {
                string line = data.substr(0, line_end);
                data.erase(0, line_end + 1);
                if(!line.empty() && line.back() == '\r')
                    line.pop_back();

                this -> process_tracker_line(line);
            }
        }

        if(this -> killswitch.load())
            _debug_print("Killswitch was activated.");

        this -> actively_listening = false;
        _debug_print("Tracker listening thread stopped.");
    }

    ///
    void Peer::process_tracker_line(const string& line)
    {
        // Middle of a multi-line REP GET reply: keep collecting the tracker file content
        if(this -> collecting_rep_get)
        {
            if(line.rfind("<REP GET END", 0) == 0)
            {
                // "<REP GET END FileMD5>" -> extract the checksum argument
                size_t last_space = line.rfind(' ');
                string claimed_md5 = (last_space != string::npos) ? line.substr(last_space + 1) : "";
                if(!claimed_md5.empty() && claimed_md5.back() == CH_COMMAND_CLOSE)
                    claimed_md5.pop_back();

                this -> collecting_rep_get = false;
                this -> process_tracker_file(this -> rep_get_content, claimed_md5);
                this -> rep_get_content.clear();
            }
            else
            {
                this -> rep_get_content += line + "\n";
            }
            return;
        }

        if(line == "<REP GET BEGIN>")
        {
            this -> collecting_rep_get = true;
            this -> rep_get_content.clear();
            return;
        }

        // Every other tracker reply is displayed on the screen, as a person testing the protocol
        // commands by hand expects to see them (e.g. "<createtracker succ>"). In demonstration mode
        // the routine acknowledgements of the peer's own automatic messages are left out.
        if(!this -> demo_mode() || !is_routine_reply(line))
            cout << this -> peer_prefix << line << endl;
    }

    ///
    void Peer::process_tracker_file(const string& content, const string& claimed_md5)
    {
        // The received tracker data is only assumed correct if its MD5 checksum
        // matches the one announced in the protocol message, as the specification requires
        optional<string> checksum = md5_of_string(content);
        if(!checksum.has_value() || claimed_md5.empty() || claimed_md5 != checksum.value())
        {
            cout << "The received tracker file data failed the MD5 checksum verification." << endl;
            return;
        }

        istringstream content_stream(content);
        TrackerFile tracker_file;
        if(!TrackerFile::try_parse_from_stream(content_stream, &tracker_file))
        {
            cout << "The received tracker file data could not be parsed." << endl;
            return;
        }

        const string filename = tracker_file.get_filename();
        string shared_dir = this -> server_config.has_value() ? this -> server_config -> shared_directory
                                                              : ".";

        // If the file is already fully present, there is nothing to download;
        // just keep the tracker server up to date
        {
            std::error_code ec;
            string existing_path = shared_dir + "/" + filename;
            if(filesystem::exists(existing_path, ec)
                && filesystem::file_size(existing_path, ec) == tracker_file.get_filesize())
            {
                std::error_code ec2;
                filesystem::remove(existing_path + TrackerFile::FILE_EXTENSION, ec2);
                this -> announce_prefix(filename, tracker_file.get_filesize());
                return;
            }
        }

        // The tracker file is saved into the local cache
        {
            filesystem::create_directories(shared_dir);
            ofstream cache(shared_dir + "/" + filename + TrackerFile::FILE_EXTENSION, ios::trunc);
            cache << content;
            cache.close();
        }

        // Guard against assembling the same file twice concurrently
        {
            lock_guard<mutex> guard(this -> downloads_mutex);
            if(this -> active_downloads.find(filename) != this -> active_downloads.end())
                return;
            this -> active_downloads.insert(filename);
        }

        // The download of the file starts automatically once the tracker file
        // has been received successfully, as the specification requires
        cout << this -> peer_prefix + "Tracker file for \"" + filename + "\" received (" + to_string(tracker_file.get_peers().size()) + " peer(s) listed). Downloading..." << endl;

        // After every newly committed segment, the tracker server is told which
        // part of the file this peer now has, so other peers can download it
        auto prefix_update = [this, filename](unsigned long long mark){ this -> announce_prefix(filename, mark); };

        MTFileAssembler assembler(shared_dir, tracker_file, cout,
                                  this -> peer_prefix, this -> client_config.chunk_delay_ms,
                                  prefix_update);
        bool complete = assembler.try_assemble();

        {
            lock_guard<mutex> guard(this -> downloads_mutex);
            this -> active_downloads.erase(filename);
        }

        if(!complete)
        {
            cout << this -> peer_prefix + "Download of \"" + filename + "\" incomplete; the cached tracker file is kept so it can resume later." << endl;
            return;
        }

        cout << this -> peer_prefix + "File " + filename + " download complete" << endl;

        // Integrity check of the downloaded file against the tracker file's MD5
        string file_path = shared_dir + "/" + filename;
        optional<string> file_md5 = md5_of_file(file_path);
        if(file_md5.has_value() && file_md5.value() == tracker_file.get_md5())
            cout << this -> peer_prefix + "MD5 checksum of \"" + filename + "\" verified." << endl;
        else
            cout << this -> peer_prefix + "WARNING: MD5 checksum of \"" + filename + "\" does not match the tracker file!" << endl;

        // The completed file's tracker file is removed from the local cache, per the specification
        std::error_code ec;
        filesystem::remove(file_path + TrackerFile::FILE_EXTENSION, ec);
    }

    ///
    bool Peer::is_listening() { return this -> actively_listening; }

    ///
    bool Peer::try_init_socket(int* error_code)
    {
        if(this -> tracker_socket_fd >= 0)
            return false;

        tracker_socket_fd = socket(
            AF_INET,
            SOCK_STREAM,
            0
        );

        return !fails_with_errno(tracker_socket_fd < 0, error_code);
    }

    ///
    bool Peer::try_connect(int* error_code)
    {
        if(this -> tracker_socket_fd < 0)
            return false;

        sockaddr* tracker_socket_addr = (sockaddr*)(&this -> client_config.tracker_addr);

        int success = connect(
            this -> tracker_socket_fd,
            tracker_socket_addr,
            sizeof(this -> client_config.tracker_addr)
        );

        if(success == 0)
        {
            // Determine this machine's own IP address as seen from the tracker connection
            sockaddr_in local_addr;
            socklen_t local_len = sizeof(local_addr);
            if(getsockname(this -> tracker_socket_fd, (sockaddr*)&local_addr, &local_len) == 0)
                this -> own_ip = ip_addr_str(local_addr);

            this -> tracker_listener = new thread(&Peer::listen_to_tracker, this);
            _debug_print("Tracker listener thread started.");
        }
        return !fails_with_errno(success == -1, error_code);
    }

    ///
    bool Peer::try_send_to_tracker(std::string message, int len, int* error_code)
    {
        if(this -> tracker_socket_fd < 0)
            return false;

        lock_guard<mutex> guard(this -> tracker_send_mutex);

        size_t sentBytes = send_string(
            this -> tracker_socket_fd,
            message
        );

        return !fails_with_errno(sentBytes == -1, error_code);
    }

    ///
    void Peer::send_to_tracker_locked(const string& message)
    {
        int error_code = 0;
        if(!this -> try_send_to_tracker(message, message.length(), &error_code))
            _debug_print("A message failed to be sent to the tracker server. Error code: " + to_string(error_code));
    }

    ///
    void Peer::set_server_config(PeerServerConfig serverConfig)
    {
        this -> server_config = serverConfig;
    }

    ///
    bool Peer::try_start_server(int* error_code)
    {
        if(!this -> server_config.has_value() || this -> share_manager != nullptr)
            return false;

        // The shared directory must exist
        filesystem::create_directories(this -> server_config -> shared_directory);

        this -> share_manager = new PeerShareManager(this -> server_config -> shared_directory, this -> demo_mode());
        if(!this -> share_manager -> try_listen_for_peers(this -> server_config -> port, &on_share_listen_error))
        {
            delete this -> share_manager;
            this -> share_manager = nullptr;
            if(error_code != nullptr)
                *error_code = errno;
            return false;
        }

        return true;
    }

    ///
    void Peer::close_server()
    {
        if(this -> share_manager == nullptr)
            return;

        _debug_print("Closing peer sharing server...");
        delete this -> share_manager;
        this -> share_manager = nullptr;
        _debug_print("Peer sharing server closed.");
    }

    ///
    void Peer::resume_incomplete()
    {
        string shared_dir = this -> server_config.has_value() ? this -> server_config -> shared_directory
                                                              : ".";

        // Scan the local tracker file cache for files that were never fully downloaded
        std::error_code ec;
        if(!filesystem::exists(shared_dir, ec))
            return;

        for(const auto& entry : filesystem::directory_iterator(shared_dir, ec))
        {
            string name = entry.path().filename().string();
            const string& ext = TrackerFile::FILE_EXTENSION;
            if(name.size() <= ext.size() || name.compare(name.size() - ext.size(), ext.size(), ext) != 0)
                continue;

            string filename = name.substr(0, name.size() - ext.size());

            // A download that is already running needs no new tracker file
            {
                lock_guard<mutex> guard(this -> downloads_mutex);
                if(this -> active_downloads.find(filename) != this -> active_downloads.end())
                    continue;
            }

            unsigned long long have = 0;
            if(filesystem::exists(shared_dir + "/" + filename, ec))
                have = (unsigned long long)filesystem::file_size(shared_dir + "/" + filename, ec);

            // Only files that are still incomplete are re-requested, as the specification requires
            ifstream cached(entry.path());
            TrackerFile cached_file;
            if(cached.is_open() && TrackerFile::try_parse_from_stream(cached, &cached_file) && have < cached_file.get_filesize())
            {
                cout << "Incomplete file \"" + filename + "\" (" + to_string(have) + "/" + to_string(cached_file.get_filesize())
                     + " bytes) found in the local cache; requesting a fresh tracker file." << endl;
                this -> send_to_tracker_locked("<GET " + name + ">\n");
            }
            cached.close();
        }
    }

    ///
    void Peer::start_update_timer()
    {
        if(this -> update_thread != nullptr)
            return;

        this -> update_killswitch.store(false);
        this -> update_thread = new thread(&Peer::update_timer_loop, this);
    }

    ///
    void Peer::update_timer_loop()
    {
        _debug_print("Periodic updatetracker thread started.");

        int interval = this -> client_config.update_interval > 0 ? this -> client_config.update_interval
                                                                 : DEFAULT_UPDATE_INTERVAL_SECONDS;

        while(!(this -> update_killswitch.load()))
        {
            // Sleep in small slices so the thread stays responsive to the killswitch
            for(int i = 0; i < interval * 10; i ++)
            {
                if(this -> update_killswitch.load())
                    break;
                this_thread::sleep_for(100ms);
            }
            if(this -> update_killswitch.load())
                break;

            if(this -> server_config.has_value() && !this -> own_ip.empty())
            {
                string shared_dir = this -> server_config -> shared_directory;
                std::error_code ec;

                // Send an updatetracker message to the tracker server for each file
                // in the peer's shared directory, as the specification requires
                for(const auto& entry : filesystem::directory_iterator(shared_dir, ec))
                {
                    if(!entry.is_regular_file(ec))
                        continue;

                    string name = entry.path().filename().string();
                    // Tracker caches and partially downloaded segments are not shared files
                    if(name.find(TrackerFile::FILE_EXTENSION) != string::npos || name.find(".part_") != string::npos)
                        continue;

                    unsigned long long size = (unsigned long long)entry.file_size(ec);
                    this -> send_to_tracker_locked(
                        "<updatetracker " + name + " 0 " + to_string(size)
                        + " " + this -> own_ip + " " + to_string(this -> server_config -> port) + ">\n");
                }

                // Ask the tracker server for the latest tracker of every file
                // that is still incomplete, so its download can resume
                this -> resume_incomplete();
            }
        }

        _debug_print("Periodic updatetracker thread stopped.");
    }

    ///
    void Peer::close_peer()
    {
        // Stop the periodic updatetracker thread
        if(this -> update_thread != nullptr)
        {
            this -> update_killswitch.store(true);
            wait_and_dispose_thread(this -> update_thread);
            this -> update_killswitch.store(false);
        }

        // Stop the file-sharing server
        this -> close_server();

        // Wait for the tracker listening thread to close
        if(this -> tracker_listener != nullptr)
        {
            this -> killswitch.store(true);
            _debug_print("Closing tracker server connection...");

            // Shut the socket down so the listening thread wakes up from recv()
            if(this -> tracker_socket_fd >= 0)
                shutdown(this -> tracker_socket_fd, SHUT_RDWR);

            wait_and_dispose_thread(this -> tracker_listener);
            this -> killswitch.store(false);

            _debug_print("Connection to tracking server closed.");
        }

        // Close the tracker socket
        if(this -> tracker_socket_fd >= 0)
        {
            _debug_print("Closing socket...");
            close(this -> tracker_socket_fd);
            this -> tracker_socket_fd = -1;
        }
    }
}
