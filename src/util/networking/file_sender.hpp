#pragma once

#include "file_transfer.hpp"

#include <istream>

using namespace std;

namespace peer_to_peer::file_transfer
{
    /// An object that sends a file to another host
    class FileSender
    {
        private:
            /// The socket file descriptor this sender writes to to obtain file data
            int send_sockfd;

            /// The input stream this sender loads received file data from
            const istream& read_from;

            /// Information about the file being sent by this sender to the receiver
            const transfer_file_info& fileinfo;

        public:
            /**
             * Creates a new file receiver
             * @param send_sockfd The socket file descriptor to write to to send the data
             * @param fileinfo Data about the file to be sent to the receiver before transmitting the file's contents
             * @param read_from The input stream to load the file data being sent from
             */
            FileSender(int send_sockfd, const transfer_file_info& fileinfo, const istream& read_from);

            /**
             * Attempts to send information about the file to the receiver
             * @param error_code The memory location to store the error code, if the send attempt fails
             * @return true if the file info was successfully sent; otherwise, false
             */
            bool try_send_info(int* error_code);
    };
}