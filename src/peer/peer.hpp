#pragma once

#include "peer/config.hpp"

// C++ Standard Library
#include <atomic>
#include <chrono>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>

// Unix Specification
#include <arpa/inet.h>
#include <unistd.h>

using namespace std;
using namespace std::chrono;
using namespace std::chrono_literals;
using namespace peer_to_peer::peer;

namespace peer_to_peer
{
    class PeerShareManager;

    class Peer
    {
        public:
            /// The time between iterations of the tracker listening loop
            static constexpr duration TRACKER_LISTEN_DELAY = 10ms;

            /// The default time between automatic updatetracker refreshes (15 minutes per the specification)
            static constexpr int DEFAULT_UPDATE_INTERVAL_SECONDS = 900;

        private:
            /// The configuration values for the client thread of this peer
            PeerClientConfig client_config;

            /// The configuration values for this peer's file-sharing server, if sharing is enabled
            optional<PeerServerConfig> server_config;

            /// The peer manager serving this peer's shared files to other peers
            PeerShareManager* share_manager;

            /// The socket used for communicating with the tracker server
            int tracker_socket_fd;

            /// The thread used to listen for responses sent by the tracker server
            thread* tracker_listener;

            /// Whether this peer's tracker listening thread is still active
            bool actively_listening;

            /// A kill switch used to terminate the connection to the tracker server and clean up resources
            atomic<bool> killswitch;

            /// A mutex that keeps messages sent to the tracker server from interleaving
            mutex tracker_send_mutex;

            /// This machine's own IP address, as seen from the tracker connection
            string own_ip;

            /// Whether the tracker listener is currently collecting a multi-line "REP GET" reply
            bool collecting_rep_get;

            /// The accumulated tracker file content of an in-progress "REP GET" reply
            string rep_get_content;

            /// The display prefix of this peer's identity ("PeerN ", or empty when no peer ID is configured)
            string peer_prefix;

            /// Filenames whose assembly is currently running (guards against duplicate downloads)
            set<string> active_downloads;

            /// The mutex protecting the active download set
            mutex downloads_mutex;

            /// The thread that periodically sends updatetracker messages to the tracker server
            thread* update_thread;

            /// A kill switch used to terminate the periodic updatetracker thread
            atomic<bool> update_killswitch;

        public:
            /**
             * Creates a new peer with the default client thread configuration
             */
            Peer();

            /**
             * Creates a new peer with a custom client thread configuration
             * @param clientConfig The configuration values for the client thread
             */
            Peer(PeerClientConfig clientConfig);

            /**
             * Clean up resources used by this peer
             */
            ~Peer();

            /**
             * Sets the configuration used by this peer's file-sharing server.
             * Without a server configuration the peer runs as a client only.
             * @param serverConfig The configuration values for the server thread
             */
            void set_server_config(PeerServerConfig serverConfig);

            /**
             * Attempts to start this peer's file-sharing server, so that other
             * peers can request file chunks from its shared folder
             * @param error_code The memory location to store the error code, if opening the server fails
             * @return true if the server thread started listening; otherwise, false
             */
            bool try_start_server(int* error_code);

            /**
             * Stops this peer's file-sharing server (if one was started)
             */
            void close_server();

        private:
             /**
             * Shared member initialization used by both constructors
             */
            void init_members();

             /**
             * Receives messages from a tracker server until its connection closes
             */
            void listen_to_tracker();

            /**
             * Handles one complete line of a tracker server reply,
             * keeping track of multi-line "REP GET" blocks
             * @param line The received line, without its line ending
             */
            void process_tracker_line(const string& line);

            /**
             * Verifies, caches, and acts on the tracker file contained in a "REP
             * GET" reply: the download of the file starts automatically
             * @param content The tracker file content inside the reply
             * @param claimed_md5 The MD5 checksum announced by the reply (from "REP GET END")
             */
            void process_tracker_file(const string& content, const string& claimed_md5);

            /**
             * The routine of the periodic updatetracker thread: announces every
             * shared file to the tracker server, and asks for fresh tracker files
             * for files that are still incomplete
             */
            void update_timer_loop();

        private:
            /**
             * Sends an announcement (an automatic updatetracker message) to the tracker server without
             * ever blocking. When the previous announcement has not left for the tracker server yet
             * (slow link) or another thread is sending, the new one is dropped: announcements are
             * cumulative ("bytes 0 to N"), so the next announcement or the periodic refresh carries the news.
             * @param message The protocol message to send (including < > and newline)
             */
            void try_announce_to_tracker(const string& message);

        public:
            /**
             * Determines whether this peer is still listening for messages from the tracker
             * @return true if the tracker listening thread is still active; otherwise, false
             */
            bool is_listening();

            /**
             * Attempts to initialize the socket and tracker address this peer will use
             * @param error_code The memory location to store the error code, if creating the socket fails
             * @return true if creation of the socket was successful; otherwise, false
             */
            bool try_init_socket(int* error_code);

            /**
             * Attempts to connect to the tracker server using the created socket
             * @param error_code The memory location to store the error code, if the connection attempt fails
             * @return true if connection was successful; otherwise, false
             */
            bool try_connect(int* error_code);

            /**
             * Attempts to send a string message to the tracker
             * @param message The message to be sent
             * @param len The length of the message
             * @param error_code The memory location to store the error code, if the send attempt fails
             * @return true if the message was successfully sent; otherwise, false
             */
            bool try_send_to_tracker(std::string message, int len, int* error_code);

            /**
             * Sends a message to the tracker server, synchronized against the
             * other threads of this peer (used by the listener and timer threads)
             * @param message The protocol message to send (including < > and newline)
             */
            void send_to_tracker_locked(const string& message);

            /**
             * Checks the local tracker file cache and the shared folder for
             * incomplete files and asks the tracker server for fresh tracker
             * files, so that their downloads resume instead of starting over
             */
            void resume_incomplete();

            /**
             * Starts the periodic updatetracker thread (interval comes from the
             * clientThreadConfig file; 15 minutes by default)
             */
            void start_update_timer();

            /**
             * Determines whether this peer displays its output in demonstration format
             * (when a peer ID is configured)
             * @return true if demonstration output formatting is active; otherwise, false
             */
            bool demo_mode() const;

            /**
             * Retrieves this peer's display prefix
             * @return "PeerN " if a peer ID is configured; otherwise, an empty string
             */
            string id_prefix() const;

            /**
             * Retrieves this peer's bare identifier (e.g. "1")
             * @return The configured peer ID, or an empty string if none is configured
             */
            string peer_id() const;

            /**
             * Announces this peer's contiguous prefix of a shared file to the
             * tracker server via updatetracker (used while downloads are in progress)
             * @param filename The name of the file being announced
             * @param end_byte The exclusive end byte of the contiguous prefix held
             */
            void announce_prefix(const string& filename, unsigned long long end_byte);

            /**
             * Closes the connection with the tracker server (if one was established)
             * and closes the socket (if one was opened)
             */
            void close_peer();
    };
}
