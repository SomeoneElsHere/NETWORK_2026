#pragma once

#include "tracker/tracker.hpp"
#include "util/networking/peer_worker.hpp"
#include "util/protocol/commands.hpp"

// C++ Standard Library
#include <chrono>
#include <string>
#include <vector>

// Unix Specification
#include <arpa/inet.h>
#include <unistd.h>

using namespace std;
using namespace std::chrono;

namespace peer_to_peer
{
    /// The command string for REQ LIST
    static const string COMMAND_REQ_LIST = "REQ LIST";
    static constexpr char CMDCH_REQ_LIST = 'R';

    static constexpr char CMDCH_GET = 'G';

    /// The command string for createtracker
    static const string COMMAND_TRACKER_CREATE = "createtracker";
    static constexpr char CMDCH_TRACKER_CREATE = 'c';

    /// The command string for updatetracker
    static const string COMMAND_TRACKER_UPDATE = "updatetracker";
    static constexpr char CMDCH_TRACKER_UPDATE = 'u';

    ///
    class TrackerPeerManager::TrackerWorker : public PeerManager::PeerWorker
    {
        public:
            /// The time between iterations of the work thread loop
            static constexpr duration WORK_DELAY = 1ms;
            
        private:
            /// An identifier string for the peer this worker is assigned to
            string peer_str;

            /**
             * Creates a blank slate worker
             */
            TrackerWorker();

        public:
            /**
             * Creates a new worker
             * @param manager The tracker peer manager that manages this worker
             * @param peer_fd The file descriptor of the socket this worker will listen on
             * @param peer_ipv4 The assigned peer's IP address
             * @param close_fd_on_completion Whether to close the socket file descriptor when this worker completes its work thread
             */
            TrackerWorker(TrackerPeerManager* manager, int peer_fd, const sockaddr_in& peer_ipv4, bool close_fd_on_completion);

            /**
             * Cleans up resources utilized by this worker
             */
            ~TrackerWorker() override;

            /**
             * Retrieves an identifier string for the peer this worker is assigned to
             * @return 
             */
            string get_peer_str();

        protected:
            /**
             * Gets a path containing a filename, and if one is present, the shared directory of this worker's manager
             * @param filename The filename to get a full string for
             * @return The specified filename, prefixed by the shared directory of this worker's owner if it has one
             */
            string get_shared_filename(string filename);

            /**
             * Retrieves the tracker peer manager of this worker
             * @return The peer manager of this worker, cast as a TrackerPeerManager.
             */
            TrackerPeerManager* get_manager() { return dynamic_cast<TrackerPeerManager*>(this -> manager); }

            /**
             * Handles a message received from this tracker peer worker's assigned peer
             * @param message_buffer A pointer to the buffer the message is stored in
             * @param message_len The length of the received message, in bytes
             * @return true, if the tracker peer worker loop should continue listening for messages, or false to terminate the worker thread
             */
            bool handle_received_message(const char* message_buffer, size_t message_len) override;

        private:
            /**
             * Attempts to parse and handle a command sent by the peer this worker is assigned to
             * @param command The command sent by the peer
             * @return true if the command was recognized and handled; otherwise, false
             */
            bool try_handle_command(const command_instance& command);

            /**
             * Sends a list containing all tracker files accessible by this worker
             */
            void handle_req_list();

            /**
             * Attempts to retrieve tracker file for the specified filename and send it to this worker's assigned peer
             * @param filename The peer-provided filename for the GET command
             */
            void handle_get_tracker(const string& filename);

            /**
             * Sends a status response to the assigned peer for a given command
             * @param command_name The name of the command that the result is for
             * @param result The result string
             */
            void send_result_string(const string& command_name, const string& result);

            /**
             * Attempts to create a new tracker file using a set of parameters passed by this worker's assigned peer
             * @param ct_args The peer-provided arguments for the createtracker command
             */
            void handle_create_tracker(const vector<string>& ct_args);

            /**
             * Attempts to update an existing tracker file using a set of parameters passed by this worker's assigned peer
             * @param ut_args The peer-provided arguments for the updatetracker command
             */
            void handle_update_tracker(const vector<string>& ut_args);
    };
}