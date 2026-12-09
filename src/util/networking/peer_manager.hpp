#pragma once

#include "util/networking/misc.hpp"
#include "util/core.hpp"
#include "util/misc.hpp"

// C++ Standard Library
#include <atomic>
#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <thread>

// Unix Specification
#include <sys/types.h>
#include <netdb.h>

using namespace std;
using namespace std::chrono_literals;

namespace peer_to_peer
{
    /**
     * A function that is called when a networking error occurs inside a peer manager's listening thread
     * @param error_code The error code that was encountered
     * @param fatal Whether the error resulted in the listening thread's termination
     */
    typedef void (*LISTEN_ERROR_HANDLER)(int error_code, bool fatal);

    /**
     * Class that manages concurrent peer connections
     */
    class PeerManager
    {
        public:
            /// The default maximum number of concurrently connected peers
            static constexpr size_t DEFAULT_MAX_PEER_COUNT = 256;

            /// The default time between iterations of the peer listening loop
            static constexpr loop_rate_t DEFAULT_PEER_LISTEN_DELAY = 10ms;
    
            /// The default time between iterations of the peer thread management loop
            static constexpr loop_rate_t DEFAULT_PEER_MANAGE_DELAY = 10ms;

            /**
             * An object that handles a peer as managed by a peer manager
             */
            class PeerWorker;

            /**
             * The possible reasons a worker is shutdown
             */
            enum worker_shutdown_reason
            {
                /// The worker hasn't actually shutdown yet
                NO_SHUTDOWN = 0,


                /// The worker shutdown of its own volition
                SELF = 0b01,

                /// The worker shutdown on its own before it could await its first message from its assigned peer
                SELF_CANCELLED = 0b000001 << 2 | SELF,

                /// The worker shutdown on its own after receiving no message from its assigned peer
                SELF_NO_MESSAGE = 0b000010 << 2 | SELF,

                /// The worker shutdown on its own after handling a message it received
                SELF_HANDLED_MESSAGE = 0b000100 << 2 | SELF,

                /// The worker shutdown due to an error receiving a message from its assigned peer
                SELF_RECEPTION_ERROR = 0b001000 << 2 | SELF,

                /// The worker shutdown due to completing its task successfully
                SELF_FINISHED_GOOD = 0b010000 << 2 | SELF,

                /// The worker shutdown due to completing its task unsuccessfully
                SELF_FINISHED_BAD = 0b100000 << 2 | SELF,


                /// The worker was shutdown by the manager that owned it
                MANAGER = 0b10,

                /// The manager's global killswitch was activated
                MANAGER_GLOBAL = 0b01 << 2 | MANAGER,

                /// The manager manually initiated the killswitch for the worker
                MANAGER_MANUAL = 0b10 << 2 | MANAGER,


                /// The worker's destructor was called before it was signaled to stop
                DESTRUCTOR = 0b01 << 2
            };

        private:
            /// The port this peer manager will listen for connections on
            uint16_t listen_port;

            /// The file descriptor of the socket that listens for incoming peer connections
            int listen_sockfd;

            /**
             * Information representing a peer connected to a peer manager
             */
            struct peer_connection
            {
                /// The worker that handles this particular peer connection
                PeerWorker* worker;

                /// The socket address of the peer this worker is assigned to
                peer_identity address;

                /// The index this struct occupies in "connected_peers", for debugging purposes.
                int DEBUG_peerarray_index;
            };

            /// A mapping between socket addresses and the slot the respective peer's connection data occupies
            map<peer_identity, int> addr_index_mappings;

            /**
             * A set of slots used to store each peer's connection data.
             * If a slot returns nullopt, that slot is empty and can be used to accept a new peer.
             */
            optional<peer_connection>* connected_peers;

            /// The next available slot in "connected_peers" that can be filled with a peer's connection data
            atomic<int> next_peer_index;

            /// The thread used to listen for and accept/decline peer connections
            thread* peer_listener;

            /// The thread used to dispose of terminated peer connection data and free up slots for new peers
            thread* peer_connection_manager;

            /// A global kill switch used to terminate all existing peer connections and clean up resources
            atomic<bool> killswitch;

            /// A kill switch used to stop the listening thread
            atomic<bool> listen_killswitch;

        public:
            /// The maximum number of peer connections this peer manager can handle at any given time
            const size_t max_peer_count;

            /// The duration of time between iterations of this peer manager's connection management thread
            const loop_rate_t peer_manage_rate;
            
            /**
             * Creates a new peer manager with default options
             */
            PeerManager();

            /**
             * Creates a new peer manager with specific options
             * @param max_peer_count The maximum number of peers the peer manager can handle at once
             * @param peer_manage_rate The timespan between the peer manager's connection management loop iterations
             */
            PeerManager(size_t max_peer_count, loop_rate_t peer_manage_rate);

            /**
             * Cleans up resources used by this peer manager object
             */
            ~PeerManager();

            /**
             * Starts the peer management thread, if it hasn't been already
             */
            void start_managing();

        private:
            /**
             * Checks for the lowest open peer slot and finishes clearing memory occupied by completed peer connections. Repeats this process until the killswitch is activated.
             */
            void manage_peer_connections();

            /**
             * Attempts to initialize the listening socket this peer manager will use
             * @param listen_port The port this peer manager will listen for connections on
             * @return true if this peer manager is ready to listen; otherwise, false
             */
            bool try_open_listen_socket(uint16_t listen_port);

            /**
             * Starts a thread used to listen for peer connections
             * @param on_error A function to be invoked if/when a networking error occurs
             * @param listen_rate The timespan between iterations of the listening thread loop
             */
            void listen_for_peers(LISTEN_ERROR_HANDLER on_error, loop_rate_t listen_rate);

        public:
            /**
             * Attempts to start the thread that listens for peers and automatically creates peer workers for them
             * @param listen_port The port this peer manager will listen for connections on
             * @param on_error The function to call if an error occurs while listening
             * @return true if the thread is successfully started; otherwise, false
             */
            bool try_listen_for_peers(uint16_t listen_port, LISTEN_ERROR_HANDLER on_error);

            /**
             * Attempts to start the thread that listens for peers and automatically creates peer workers for them
             * @param listen_port The port this peer manager will listen for connections on
             * @param on_error The function to call if an error occurs while listening
             * @param listen_rate The timespan between iterations of the listening thread loop
             * @return true if the thread is successfully started; otherwise, false
             */
            bool try_listen_for_peers(uint16_t listen_port, LISTEN_ERROR_HANDLER on_error, loop_rate_t listen_rate);

            /**
             * Determines whether this peer manager's listening thread is currently active
             */
            bool is_listening();

            /**
             * Stops this peer manager's listening thread
             */
            void stop_listening();

            /**
             * Manually shuts down a peer connection
             * @param peer_ipv4 The IPv4 address of the peer
             */
            void close_peer_connection(sockaddr_in peer_ipv4);

            /**
             * Retrieves the number of peer workers currently being managed by this object
             * @return The number of peer workers currently owned by this manager
             */
            int get_worker_count();

        protected:
            /**
             * Attempts to open a peer connection and assign a peer worker to it
             * @param peer_ipv4 The IPv4 address of the peer
             * @param data An optional pointer to data to be passed to the worker when creating it
             * @param use_accept Whether opening this connection should use accept (true) or connect (false)
             * @return The result indicating the success/failure of opening this peer connection
             */
            op_result try_open_peer_connection(sockaddr_in peer_ipv4, optional<void*> data, bool use_accept);

            /**
             * Creates a new peer worker object to be assigned to a peer, if one is needed
             * @param peer_fd The file descriptor of the socket this peer worker will listen on
             * @param peer_ipv4 The assigned peer's IP address
             * @param data An optional pointer to data passed with the worker
             * @return A peer worker to communicate with the specified peer, or nullptr if no peer worker is to be assigned to the peer
             */
            virtual PeerWorker* create_new_worker(int peer_fd, sockaddr_in peer_ipv4, optional<void*> data);
    };
}