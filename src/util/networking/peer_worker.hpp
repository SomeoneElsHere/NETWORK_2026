#pragma once

#include "util/misc.hpp"
#include "util/networking/peer_manager.hpp"

// C++ Standard Library
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

// Unix Specification
#include <sys/types.h>
#include <netdb.h>

using namespace std;
using namespace std::chrono;
using namespace std::chrono_literals;

namespace peer_to_peer
{
    ///
    class PeerManager::PeerWorker
    {
        public:
            /// The default timespan between iterations of a peer worker's work loop
            static constexpr loop_rate_t DEFAULT_WORK_RATE = 1ms;

            /// The default size for the peer message buffer
            static constexpr size_t DEFAULT_MESSAGE_BUFFER_SIZE = 255;

        private:
            /// The file descriptor corresponding to the socket this worker listens for messages from its assigned peer on
            atomic<int> peer_fd;

            /// The thread this worker is using to communicate with its assigned peer
            thread* work_thread;

            /// A mutex lock used to keep resources utilized by this worker safe
            mutex* lock;

            /// Whether this worker has completed its work with its assigned peer and is ready to be disposed of
            bool completed;

            /// Whether this worker should terminate ASAP
            atomic<bool> killswitch;

            /// The buffer used by this peer worker to store messages received from a peer; if nullptr, worker completes loop immediately
            char* message_buffer;

            /// The size of the message buffer
            size_t message_buffer_size;

        protected:
            /// The peer manager object that owns this peer
            PeerManager* manager;

            /// The reason this worker is being shutdown, if it is; otherwise, returns NO_SHUTDOWN
            worker_shutdown_reason shutdown_reason;

            /// The last errno value encountered during a work loop iteration
            int error_code;
                
        public:
            /// The IP address and port of the peer
            const peer_identity peer_id;
            
            /// The duration of time between iterations of the peer worker's work thread loop
            const loop_rate_t work_rate;

            /// Whether to close the socket file descriptor when this worker completes its work thread
            const bool close_fd_on_completion;

        private:
            /**
             * Creates a blank slate worker
             */
            PeerWorker();

        public:
            /**
             * Creates a new peer worker
             * @param manager The peer manager that owns this worker
             * @param peer_fd The file descriptor of the socket this worker will listen on
             * @param peer_id The assigned peer's IP address and port
             * @param work_rate The timespan between peer worker loop iterations
             * @param close_fd_on_completion Whether to close the socket file descriptor when this worker completes its work thread
             * @param message_buffer_size The size of the message buffer this worker will use
             */
            PeerWorker(PeerManager* manager, int peer_fd, const peer_identity& peer_id, loop_rate_t work_rate, bool close_fd_on_completion, size_t message_buffer_size);

            /**
             * Cleans up resources used by this peer worker
             */
            virtual ~PeerWorker();

            /**
             * Starts the work loop thread used by this peer worker, if it hasn't already
             */
            void start_working();

            /**
             * Checks whether this peer worker has been signaled to stop, or is in the midst of stopping
             * @return true if this peer worker has already been, or does not need to be, signaled to stop; otherwise, false
             */
            bool is_stopping();

            /**
             * Checks whether this peer worker has completed its work with its assigned peer
             * @return true if this peer worker has completed its work with its assigned peer and is ready to be disposed of; otherwise, false
             */
            bool is_complete();

            /**
             * Signals to this peer worker that it should terminate ASAP. Shuts down the socket if it hasn't been already.
             * @param reason The cause of the shutdown of this worker
             */
            void signal_to_stop(worker_shutdown_reason reason);

            /**
             * Blocks the remaining thread until this peer worker has completed
             */
            void wait_for_completion();

        private:
            /**
             * The function used by this peer worker's thread
             */
            void work();

        protected:
            /**
             * Retrieves the file descriptor corresponding to the socket this worker listens for messages from its assigned peer on
             * @return The file descriptor corresponding to the socket this worker listens for messages from its assigned peer on
             */
            int get_peer_socket_fd();

            /**
             * Determines whether the killswitch for this peer worker has been activated
             * @return true if this peer worker's killswitch has been activated; otherwise, false
             */
            bool killswitch_activated();

            /**
             * Performs any initialization work before beginning the message reception loop (but after the connection to the peer is established)
             * @return true if this worker should go ahead and begin the message reception loop, or false if it should cancel instead
             */
            virtual bool init_worker();
            
            /**
             * Performs one iteration of work in the work thread. By default, this method waits to receive a message from a peer, then handles
             * it (or the lack thereof) accordingly.
             */
            virtual bool work_iterate();

            /**
             * Handles a situation where no bytes were received from this peer worker's assigned peer.
             * Only used in the base implementation of work_iterate().
             * @return true, if the peer worker loop should continue listening for messages, or false to terminate the worker thread
             */
            virtual bool handle_no_message();

            /**
             * Handles a message received from this peer worker's assigned peer.
             * Only used in the base implementation of work_iterate().
             * @param message_buffer A pointer to the buffer the message is stored in
             * @param message_len The length of the received message, in bytes
             * @return true, if the peer worker loop should continue listening for messages, or false to terminate the worker thread
             */
            virtual bool handle_received_message(const char* message_buffer, size_t message_len);

            /**
             * Handles a situation where attempting to receive a message from this peer worker's assigned peer caused an error.
             * Only used in the base implementation of work_iterate().
             * The error code that was returned when attempting to receive a message is stored in error_code.
             */
            virtual void handle_reception_error();

            /**
             * Handles a situation where the peer worker is being shutdown.
             * The reason for the shutdown is stored in the shutdown_reason field.
             * If relevant, the last value of errno is set in error_code.
             */
            virtual void handle_shutdown();
    };
}