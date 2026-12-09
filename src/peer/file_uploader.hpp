#pragma once

#include "util/core.hpp"
#include "util/networking/file_segmentation.hpp"
#include "util/networking/peer_manager.hpp"
#include "util/networking/peer_worker.hpp"
#include "util/protocol/commands.hpp"
#include "util/protocol/tracker_files.hpp"

#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

using namespace std;

namespace peer_to_peer 
{
    ///
    class MTUploadPeerManager : public PeerManager
    {
        public:
            /**
             * A peer worker that is assigned to upload a given segment of a file to a particular peer
             */
            class FileUploadWorker;

        private:
            /// The shared directory where all files are stored
            const string& shared_directory;

        public:
            /**
             * Creates a new peer manager for uploading files to other peers
             * @param shared_directory The shared directory of this upload
             */
            MTUploadPeerManager(const string& shared_directory);

        protected:
            /**
             * Creates a new file upload worker
             */
            PeerWorker* create_new_worker(int peer_fd, sockaddr_in peer_ipv4, optional<void*> data) override;
    };

    ///
    class MTUploadPeerManager::FileUploadWorker : public PeerManager::PeerWorker
    {       
        private:
            /// An identifier string for the peer this worker is assigned to
            string peer_str;

            /**
             * Creates a blank slate worker
             */
            FileUploadWorker();

        public:
            /**
             * Creates a new worker
             * @param manager The upload peer manager that manages this worker
             * @param peer_fd The file descriptor of the socket this worker will listen on
             * @param peer_ipv4 The assigned peer's IP address
             * @param close_fd_on_completion Whether to close the socket file descriptor when this worker completes its work thread
             */
            FileUploadWorker(MTUploadPeerManager* manager, int peer_fd, const sockaddr_in& peer_ipv4, bool close_fd_on_completion);

            /**
             * Cleans up resources utilized by this worker
             */
            ~FileUploadWorker() override;

        protected:
            /**
             * Gets a path containing a filename, and if one is present, the shared directory of this worker's manager
             * @param filename The filename to get a full string for
             * @return The specified filename, prefixed by the shared directory of this worker's owner if it has one
             */
            string get_shared_filename(string filename);

            /**
             * Retrieves the upload peer manager of this worker
             * @return The peer manager of this worker, cast as a MTUploadPeerManager.
             */
            MTUploadPeerManager* get_manager() { return dynamic_cast<MTUploadPeerManager*>(this -> manager); }

            /**
             * Handles a message received from this tracker peer worker's assigned peer
             * @param message_buffer A pointer to the buffer the message is stored in
             * @param message_len The length of the received message, in bytes
             * @return true, if the tracker peer worker loop should continue listening for messages, or false to terminate the worker thread
             */
            bool handle_received_message(const char* message_buffer, size_t message_len) override;
    };
}