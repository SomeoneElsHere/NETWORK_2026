#pragma once

#include "file_transfer.hpp"

#include <ostream>

using namespace std;

namespace peer_to_peer::file_transfer
{
    /// An object that receives a file from another host
    class FileReceiver
    {
        private:
            /// The socket file descriptor this receiver reads from to obtain file data
            int receive_sockfd;

            /// The output stream this receiver saves received file data to
            const ostream& write_to;

            /**
             * Information about the file being received from the sender
             * If nullopt, the file information hasn't been received yet.
             */
            optional<transfer_file_info> fileinfo;

        public:
            /**
             * Creates a new file receiver
             * @param receive_sockfd The socket file descriptor to read from to receive the data
             * @param write_to The output stream to save the file data being received to
             */
            FileReceiver(int receive_sockfd, const ostream& write_to);

            /**
             * Attempts to receive information about the file from the sender
             * @return true if the file info was successfully received; otherwise, false
             */
            bool try_receive_info(int* error_code);
    };
}