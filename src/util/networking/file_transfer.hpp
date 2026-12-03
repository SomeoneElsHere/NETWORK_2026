#pragma once

#include "util/md5.hpp"

#include <cstddef>

using namespace std;

namespace peer_to_peer::file_transfer
{
    

    /// A set of values that relay information about a file being transferred
    struct transfer_file_info
    {
        /// The full size of the file being transferred, in bytes
        size_t full_size;

        /// The MD5 hash of the complete file
        string file_md5;
    };
}