#include "file_sender.hpp"

#include "util/networking/file_transfer.hpp"
#include "util/misc.hpp"

#include <sys/socket.h>

using namespace std;
using namespace peer_to_peer;

namespace peer_to_peer::file_transfer
{
    ///
    FileSender::FileSender(int send_sockfd, const transfer_file_info& fileinfo, const istream& read_from) :
        send_sockfd(send_sockfd),
        fileinfo(fileinfo),
        read_from(read_from)
    {}

    ///
    bool FileSender::try_send_info(int* error_code)
    {
        int success = send(this -> send_sockfd, (void*)&(this -> fileinfo), sizeof(this -> fileinfo), 0);
        return !fails_with_errno(success == -1, error_code);
    }
}