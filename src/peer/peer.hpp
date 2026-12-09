#pragma once

#include "peer/config.hpp"
#include "peer/file_downloader.hpp"

#include "peer/file_uploader.hpp"
#include "util/core.hpp"

// C++ Standard Library
#include <atomic>
#include <chrono>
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
    /** 
     * Represents the state of a peer's tracker thread, specifically in regards to messages it receives.
     * NOTE: This struct will self-mutate when its instance methods are called.
     */
    struct peer_msg_state
    {
        /// The message queue used by this state
        EncapsulatedMessageQueue msg_queue;

        /// Whether the state is unfinished
        bool unfinished;

        /// The command representative of the mode the peer was in
        optional<string> mode;

        /// The current step of this mode
        int mode_step;

        /// The number of expected steps to be made. May not be used.
        int mode_stepcount = -1;

        /// An optional tracker file
        optional<TrackerFile> tf_info;

        /// The last "transmitted" string content
        string content;

        /// Resets the mode and mode step values
        void reset() { 
            this -> mode = nullopt;
            this -> mode_step = 0;
            this -> mode_stepcount = -1;
            this -> tf_info = nullopt;
        }

        /// Increments the mode step by one
        void next_step() { this -> mode_step ++; }
    };

    class Peer
    {
        public:
            /// The time between iterations of the tracker listening loop
            static constexpr duration TRACKER_LISTEN_DELAY = 10ms;

        private:
            /// The configuration values for the client thread of this peer
            PeerClientConfig client_config;

            /// The configuration values for the server thread of this peer
            PeerServerConfig server_config;
    
            /// The socket used for communicating with the tracker server
            int tracker_socket_fd;

            /// The thread used to listen for responses sent by the tracker server
            thread* tracker_listener;

            /// Whether this peer's tracker listening thread is still active
            bool actively_listening;

            /// A kill switch used to terminate the connection to the tracker server and clean up resources
            atomic<bool> killswitch;

            /// Whether the tracker listener thread has completed
            //bool completed;

            /// Object that responds to peers requesting files
            MTUploadPeerManager* uploader;

            /// If a response to a GET command was received, the object responsible for downloading the file
            MTFileDownloader* downloader;

        public:
            /**
             * Creates a new peer with the default client thread configuration
             */
            Peer();

            /**
             * Creates a new peer with a custom client thread configuration
             * @param clientConfig The configuration values for the client thread
             * @param serverConfig The configuration values for the server thread
             */
            Peer(PeerClientConfig clientConfig, PeerServerConfig serverConfig);

            /**
             * Clean up resources used by this peer
             */
            ~Peer();

        private:
             /**
             * Receives messages from a tracker server until its connection closes
             */
            void listen_to_tracker();

            /**
             * Handles the current set of messages in a message queue
             * @param state The message handling state
             * @param terminated Whether the loop should terminate
             */
            void handle_messages(peer_msg_state& state, bool& terminated);

        public:
            /**
             * Determines whether this peer is still listening for messages from the tracker
             * @return true if the tracker listening thread is still active; otherwise, false
             */
            bool is_listening();

            /**
             * Attempts to initialize the socket and tracker address this peer will use
             * @return The result indicating the success/failure of initializing the socket
             */
            op_result try_init_socket();

            /**
             * Attempts to connect to the tracker server using the created socket
             * @param error_code The memory location to store the error code, if the connection attempt fails
             * @return The result indicating the success/failure of connecting to the tracker server
             */
            op_result try_connect();

            /**
             * Attempts to send a string message to the tracker
             * @param message The message to be sent
             * @param len The length of the message
             * @return The result indicating the success/failure of sending the message to the tracker
             */
            op_result try_send_to_tracker(std::string message, int len);

            /**
             * Starts listening for peers to send GET requests
             */
            op_result listen_for_peers();

            /**
             * Closes the connection with the tracker server (if one was established)
             * and closes the socket (if one was opened)
             */
            void close_peer();
    };
}