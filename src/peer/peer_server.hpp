#pragma once

#include "util/networking/peer_manager.hpp"
#include "util/networking/peer_worker.hpp"

// C++ Standard Library
#include <fstream>
#include <string>
#include <vector>

// Unix Specification
#include <arpa/inet.h>

using namespace std;

namespace peer_to_peer
{
    /**
     * A peer manager used by a peer program to serve file chunks to other peers.
     * Configured by serverThreadConfig.cfg (port + shared folder).
     */
    class PeerShareManager : public PeerManager
    {
        public:
            /**
             * A worker that answers the chunk requests of one connected peer
             */
            class PeerShareWorker;

        private:
            /// A reference to the directory this peer shares files from
            const string& shared_directory;

            /// Whether per-request activity logs are suppressed (demonstration mode)
            bool quiet_activity;

        public:
            /**
             * Creates a new peer share manager
             * @param shared_directory The directory this peer shares files from
             * @param quiet_activity Whether per-request activity logs are suppressed (demonstration mode)
             */
            PeerShareManager(const string& shared_directory, bool quiet_activity = false);

        protected:
            /**
             * Creates a new share worker to be assigned to a peer
             * @param peer_fd The file descriptor of the peer
             * @param peer_ipv4 The IP address of the assigned peer
             * @return A share worker for the peer, or nullptr if sharing is disabled
             */
            PeerWorker* create_new_worker(int peer_fd, sockaddr_in peer_ipv4) override;
    };

    /**
     * Serves "<GET filename start_byte end_byte>" chunk requests from the peer's
     * shared folder. Chunk size above MAX_CHUNK_SIZE (1024 bytes) is strictly
     * refused with "<GET invalid>\n", as the specification requires.
     */
    class PeerShareManager::PeerShareWorker : public PeerManager::PeerWorker
    {
        private:
            /// A reference to the directory this peer shares files from
            const string& shared_directory;

            /// Whether per-request activity logs are suppressed (demonstration mode)
            bool quiet_activity;

            /// An identifier string for the peer this worker is assigned to
            string peer_str;

            /// Leftover bytes of an incomplete protocol line that arrived split across TCP segments
            string pending_data;

        public:
            /**
             * Creates a new share worker
             * @param manager The peer share manager that manages this worker
             * @param peer_fd The file descriptor of the socket this worker listens on
             * @param peer_ipv4 The assigned peer's IP address
             * @param close_fd_on_completion Whether to close the socket file descriptor when this worker completes its work thread
             */
            PeerShareWorker(PeerShareManager* manager, int peer_fd, const sockaddr_in& peer_ipv4, bool close_fd_on_completion);

        protected:
            /**
             * Handles a "<GET filename start_byte end_byte>" chunk request from this worker's assigned peer
             * @param message_buffer A pointer to the buffer the message is stored in
             * @param message_len The length of the received message, in bytes
             * @return true to keep the connection open for further chunk requests; otherwise, false
             */
            bool handle_received_message(const char* message_buffer, size_t message_len) override;

        private:
            /**
             * Retrieves an identifier string for the peer this worker is assigned to
             * @return The identifier string (address:port) of the assigned peer
             */
            string get_peer_str();

            /**
             * Attempts to send the requested chunk of the requested file to this worker's assigned peer
             * @param args The parsed arguments of the GET command: [filename, start_byte, end_byte]
             */
            void handle_get_chunk(const vector<string>& args);
    };
}
