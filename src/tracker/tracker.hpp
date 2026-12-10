#pragma once

#include "tracker/config.hpp"
#include "util/networking/peer_manager.hpp"
#include "util/networking/peer_worker.hpp"

// Unix Specification
#include <arpa/inet.h>
#include <netinet/in.h>
#include <unistd.h>

using namespace std::chrono;
using namespace std::chrono_literals;

using namespace peer_to_peer::tracker;

namespace peer_to_peer
{
    class TrackerPeerManager : public PeerManager
    {
        public:
            /**
             * A worker that is assigned by a tracker to handle a message from a peer
             */
            class TrackerWorker;

        private:
            /// A reference to the string containing the directory this tracker peer manager stores files in
            const string& shared_directory;

            /// The number of seconds without an updatetracker before a peer is considered dead
            const int dead_peer_timeout;
        
        public:
            /**
             * Creates a new peer manager to be used by a tracker server
             */
            TrackerPeerManager(const TrackerServerConfig& tracker_config);

        protected:
            /**
             * Creates a new tracker server peer worker to be assigned to a peer
             * @param peer_fd The file descriptor of the peer
             * @param peer_ipv4 The IP address of the assigned peer
             * @return A tracker server peer worker
             */
            PeerWorker* create_new_worker(int peer_fd, sockaddr_in peer_ipv4) override;
    };

    class Tracker
    {
        private:
            /// The configuration values for this tracker server
            TrackerServerConfig tracker_config;

            /// The self-appointed IP address used by this tracker server
            sockaddr_in tracker_addr;

            /// The object that manages peer connections to this tracker server
            PeerManager* peer_manager;

        public:
            /**
             * Creates a new tracker server with the default configuration
             */
            Tracker();

            /**
             * Creates a new tracker server with a custom configuration
             * @param trackerConfig The configuration values for the tracker server
             */
            Tracker(TrackerServerConfig trackerConfig);

            /**
             * Clean up resources used by this tracker server
             */
            ~Tracker();

        public:
            /**
             * Determines whether this tracker server is currently listening for peers
             */
            bool is_listening();

            /**
             * Attempts to initialize the socket this tracker server will use
             * @return true if the tracker server is ready to listen; otherwise, false
             */
            bool try_init();

            /**
             * Starts a thread that listens for peers and creates worker threads when a connection with a peer is established
             * @param on_error The function to call if an error occurs while listening
             * @return true if the thread is started; otherwise, false
             */
            bool try_listen_for_peers(LISTEN_ERROR_HANDLER on_error);

            /**
             * Closes all existing connections with peers and shuts down the tracker server
             */
            void close_server();
    };
}